// Updates: Beim Start fragt die App GitHub nach dem neuesten Release. Ist dort eine hoehere Versionsnummer,
// erscheint oben rechts ein Hinweis mit den Neuerungen.
//
//   PC:      "Jetzt aktualisieren" laedt das Windows-ZIP des Releases, beendet die App, ersetzt die
//            Programmdateien (Bots, Plugins, Schriften) und startet die neue Version. Deine Partien,
//            Einstellungen und eigenen Mods liegen in Dokumente\ChessEngine und bleiben unberuehrt,
//            ebenso der Ordner engines (Stockfish).
//   Android: "Jetzt aktualisieren" laedt die APK in der App, prueft sie (gleiche App, hoehere Version) und
//            oeffnet den Installer von Android. Einen Tipp auf "Installieren" verlangt Android immer.
//
// Kein eigener Server: nur die oeffentliche GitHub-API. Es werden keine persoenlichen Daten gesendet.

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "ui/icons.hpp"

#include <SDL.h>

#include <cmath>
#include <cstdio>
#include <fstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#endif
#ifdef __ANDROID__
#include <jni.h>
#endif

#ifndef CHESS_VERSION
#define CHESS_VERSION "0.0.0"
#endif

namespace chess::ui {

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// HTTPS-Abruf ueber WinHTTP (nutzt die Zertifikate und den Proxy von Windows). Folgt Weiterleitungen
// (GitHub leitet Downloads auf einen Datei-Server um). `sink` bekommt die Daten stueckweise.
template <class Sink>
bool winGet(const std::string& url, bool api, Sink&& sink, std::atomic<long long>* total, std::string& err) {
    const std::wstring wurl = widen(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {}, path[2048] = {}, extra[1024] = {};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2048;
    uc.lpszExtraInfo = extra;
    uc.dwExtraInfoLength = 1024;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) {
        err = "ungültige Adresse";
        return false;
    }
    const std::wstring target = std::wstring(path) + extra;
    bool ok = false;
    HINTERNET ses = WinHttpOpen(L"ChessEngine-Updater", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses)  // aelteres Windows: ohne automatische Proxy-Erkennung
        ses = WinHttpOpen(L"ChessEngine-Updater", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET con = ses ? WinHttpConnect(ses, host, uc.nPort, 0) : nullptr;
    HINTERNET req = con ? WinHttpOpenRequest(con, L"GET", target.c_str(), nullptr, WINHTTP_NO_REFERER,
                                             WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                        : nullptr;
    if (req) {
        WinHttpSetTimeouts(req, 10000, 10000, 15000, 60000);
        const wchar_t* headers = api ? L"Accept: application/vnd.github+json\r\n" : WINHTTP_NO_ADDITIONAL_HEADERS;
        if (WinHttpSendRequest(req, headers, api ? static_cast<DWORD>(-1L) : 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(req, nullptr)) {
            DWORD code = 0, size = sizeof(code);
            WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code,
                                &size, WINHTTP_NO_HEADER_INDEX);
            if (code == 200) {
                if (total) {
                    DWORD len = 0;
                    size = sizeof(len);
                    if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                            &len, &size, WINHTTP_NO_HEADER_INDEX))
                        total->store(len);
                }
                ok = true;
                std::string buf;
                for (;;) {
                    DWORD avail = 0;
                    if (!WinHttpQueryDataAvailable(req, &avail)) {
                        ok = false;
                        err = "Verbindung abgebrochen";
                        break;
                    }
                    if (avail == 0) break;
                    buf.resize(avail);
                    DWORD got = 0;
                    if (!WinHttpReadData(req, buf.data(), avail, &got)) {
                        ok = false;
                        err = "Verbindung abgebrochen";
                        break;
                    }
                    if (!sink(buf.data(), got)) {
                        ok = false;
                        err = "Datei nicht schreibbar";
                        break;
                    }
                }
            } else {
                err = code == 404 ? "noch kein Release veröffentlicht" : code == 403 ? "GitHub-Limit erreicht, später nochmal"
                                                                       : "Antwort " + std::to_string(code);
            }
        } else {
            err = "keine Verbindung zu GitHub";
        }
    } else {
        err = "keine Verbindung zu GitHub";
    }
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    if (ses) WinHttpCloseHandle(ses);
    return ok;
}
#endif

#ifdef __ANDROID__
// HTTPS ueber Java (ChessActivity.httpGet): Android bringt die Zertifikate mit.
std::string androidGet(const std::string& url, std::string& err) {
    JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    jobject act = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !act) {
        err = "kein Zugriff aufs Netz";
        return {};
    }
    std::string out;
    jclass cls = env->GetObjectClass(act);  // eigene Klasse ueber das Objekt: FindClass geht in Threads nicht
    jmethodID m = env->GetStaticMethodID(cls, "httpGet", "(Ljava/lang/String;)[B");
    if (m) {
        jstring ju = env->NewStringUTF(url.c_str());
        auto bytes = static_cast<jbyteArray>(env->CallStaticObjectMethod(cls, m, ju));
        if (env->ExceptionCheck()) env->ExceptionClear();
        if (bytes) {
            const jsize n = env->GetArrayLength(bytes);
            out.resize(static_cast<size_t>(n));
            env->GetByteArrayRegion(bytes, 0, n, reinterpret_cast<jbyte*>(out.data()));
            env->DeleteLocalRef(bytes);
        } else {
            err = "keine Verbindung zu GitHub (oder noch kein Release)";
        }
        env->DeleteLocalRef(ju);
    } else {
        if (env->ExceptionCheck()) env->ExceptionClear();
        err = "Update-Prüfung nicht verfügbar";
    }
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(act);
    return out;
}
#endif

#ifdef __ANDROID__
// Statische Methode von ChessActivity aufrufen (Klasse ueber das Objekt, FindClass geht in Threads nicht)
template <class F>
auto withActivity(F&& f) -> decltype(f(static_cast<JNIEnv*>(nullptr), jclass{})) {
    using R = decltype(f(static_cast<JNIEnv*>(nullptr), jclass{}));
    JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    jobject act = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !act) return R{};
    jclass cls = env->GetObjectClass(act);
    R r = f(env, cls);
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(act);
    return r;
}

long long androidLong(const char* name) {
    return withActivity([&](JNIEnv* env, jclass cls) -> long long {
        jmethodID m = env->GetStaticMethodID(cls, name, "()J");
        return m ? static_cast<long long>(env->CallStaticLongMethod(cls, m)) : 0;
    });
}

bool androidBool(const char* name) {
    return withActivity([&](JNIEnv* env, jclass cls) -> bool {
        jmethodID m = env->GetStaticMethodID(cls, name, "()Z");
        return m && env->CallStaticBooleanMethod(cls, m);
    });
}

void androidVoid(const char* name) {
    withActivity([&](JNIEnv* env, jclass cls) -> int {
        if (jmethodID m = env->GetStaticMethodID(cls, name, "()V")) env->CallStaticVoidMethod(cls, m);
        return 0;
    });
}

// Laedt die APK in den Cache der App; "" = ok, sonst Fehlertext
std::string androidDownload(const std::string& url) {
    std::string err = withActivity([&](JNIEnv* env, jclass cls) -> std::string {
        jmethodID m = env->GetStaticMethodID(cls, "downloadUpdate", "(Ljava/lang/String;)Ljava/lang/String;");
        if (!m) return "Update nicht verfügbar";
        jstring ju = env->NewStringUTF(url.c_str());
        auto res = static_cast<jstring>(env->CallStaticObjectMethod(cls, m, ju));
        std::string out;
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            out = "Download abgebrochen";
        } else if (res) {
            const char* c = env->GetStringUTFChars(res, nullptr);
            out = c ? c : "Fehler";
            env->ReleaseStringUTFChars(res, c);
            env->DeleteLocalRef(res);
        }
        env->DeleteLocalRef(ju);
        return out;
    });
    return err;
}
#endif

std::string fetchLatest(std::string& err) {
#ifdef _WIN32
    std::string body;
    if (!winGet(net::kUpdateApi, true, [&](const char* d, DWORD n) { body.append(d, n); return body.size() < 4'000'000; }, nullptr, err))
        return {};
    return body;
#elif defined(__ANDROID__)
    return androidGet(net::kUpdateApi, err);
#else
    err = "auf diesem System nicht verfügbar";
    return {};
#endif
}

std::string megabytes(long long bytes) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return buf;
}

}  // namespace

void GuiApp::startUpdateCheck(bool manual) {
    if (upd_.checking || upd_.downloading) return;
    upd_.checking = true;
    upd_.manual = manual;
    upd_.started = true;
    upd_.status = tr("Suche nach Updates …");
    auto errOut = upd_.checkError;
    upd_.check = std::async(std::launch::async, [errOut] {
        std::string err;
        std::string body = fetchLatest(err);
        *errOut = err;
        return body;
    });
}

void GuiApp::updateTick() {
    using namespace std::chrono_literals;
    // Einmal je Start, kurz nachdem die App da ist (nicht im Testmodus)
    if (!upd_.started && !sandbox_ && settings_.checkUpdates && ImGui::GetTime() > 4.0) startUpdateCheck(false);
    if (upd_.checking && upd_.check.valid() && upd_.check.wait_for(0ms) == std::future_status::ready) {
        upd_.checking = false;
        const std::string body = upd_.check.get();
        std::string err = *upd_.checkError;
        std::optional<net::Release> r;
        if (!body.empty()) r = net::parseRelease(body, &err);
        if (!r) {
            upd_.status = std::string(tr("Update-Prüfung: ")) + tr(err.c_str());
            if (upd_.manual) setStatus(upd_.status);
        } else if (net::compareVersions(r->version, CHESS_VERSION) > 0) {
            upd_.status = tr("Version ") + r->version + tr(" ist verfügbar");
            const bool skipped = r->version == settings_.skippedVersion;
            upd_.latest = std::move(r);
            if (upd_.manual || !skipped) upd_.show = true;
        } else {
            upd_.latest.reset();
            upd_.status = tr("Du hast die neueste Version.");
            if (upd_.manual) setStatus(upd_.status);
        }
    }
#ifdef __ANDROID__
    if (upd_.downloading) {  // Fortschritt aus Java
        upd_.done->store(androidLong("updateDone"));
        if (const long long t = androidLong("updateTotal"); t > 0) upd_.total->store(t);
    }
    // Nach "Unbekannte Apps installieren erlauben": sobald erlaubt, geht es von selbst weiter
    if (upd_.waitPermission && ImGui::GetTime() > upd_.permCheckAt) {
        upd_.permCheckAt = ImGui::GetTime() + 1.0;
        if (androidBool("canInstallUpdates")) {
            upd_.waitPermission = false;
            finishUpdate();
        }
    }
#endif
    if (upd_.downloading && upd_.download.valid() && upd_.download.wait_for(0ms) == std::future_status::ready) {
        upd_.downloading = false;
        const std::string err = upd_.download.get();
        if (err.empty()) {
            finishUpdate();
        } else {
            upd_.status = std::string(tr("Download fehlgeschlagen: ")) + tr(err.c_str());
            setStatus(upd_.status);
        }
    }
}

void GuiApp::beginUpdate() {
    if (!upd_.latest || upd_.downloading) return;
    const net::Release& r = *upd_.latest;
#ifdef __ANDROID__
    // In der App laden (mit Fortschritt), danach oeffnet sich der Installer von Android
    const net::ReleaseAsset* apk = net::pickAsset(r, net::UpdatePlatform::Android);
    if (!apk || sandbox_) {
        setStatus(tr("Keine APK im Release – die Seite wird geöffnet"));
        SDL_OpenURL(r.pageUrl.c_str());
        return;
    }
    upd_.done->store(0);
    upd_.total->store(apk->size);
    upd_.downloading = true;
    upd_.installerOpened = false;
    upd_.waitPermission = false;
    upd_.status = tr("Lädt Version ") + r.version + " …";
    const std::string url = apk->url;
    upd_.download = std::async(std::launch::async, [url] { return androidDownload(url); });
#elif defined(_WIN32)
    const net::ReleaseAsset* zip = net::pickAsset(r, net::UpdatePlatform::Windows);
    // Programmordner beschreibbar? (z. B. nicht unter "Programme" ohne Adminrechte)
    bool writable = false;
    {
        const fs::path probe = exeDir_ / ".update_probe";
        std::ofstream t(probe);
        writable = static_cast<bool>(t);
        t.close();
        std::error_code ec;
        fs::remove(probe, ec);
    }
    if (!zip || !writable || sandbox_) {
        setStatus(!zip ? tr("Kein Windows-Paket im Release – die Seite wird geöffnet")
                       : sandbox_ ? tr("Im Testmodus wird nichts installiert – die Seite wird geöffnet")
                                  : tr("Programmordner ist schreibgeschützt – die Seite wird geöffnet"));
        SDL_OpenURL(r.pageUrl.c_str());
        return;
    }
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / "ChessEngine-update";
    fs::create_directories(dir, ec);
    upd_.zip = dir / "update.zip";
    upd_.done->store(0);
    upd_.total->store(zip->size);
    upd_.downloading = true;
    upd_.status = tr("Lädt Version ") + r.version + " …";
    const std::string url = zip->url;
    const fs::path target = upd_.zip;
    auto done = upd_.done, total = upd_.total;
    upd_.download = std::async(std::launch::async, [url, target, done, total] {
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        if (!out) return std::string("Datei nicht schreibbar");
        std::string err;
        const bool ok = winGet(url, false,
                               [&](const char* d, DWORD n) {
                                   out.write(d, n);
                                   done->fetch_add(n);
                                   return static_cast<bool>(out);
                               },
                               total.get(), err);
        out.close();
        if (!ok) return err.empty() ? std::string("unbekannter Fehler") : err;
        // Ein ZIP beginnt mit "PK"
        std::ifstream check(target, std::ios::binary);
        char sig[2] = {};
        check.read(sig, 2);
        if (sig[0] != 'P' || sig[1] != 'K') return std::string("kein gültiges ZIP");
        return std::string();
    });
#else
    SDL_OpenURL(r.pageUrl.c_str());
#endif
}

void GuiApp::finishUpdate() {
#ifdef __ANDROID__
    // Einmalig muss ChessEngine Installationen anstossen duerfen; danach oeffnet sich der Installer
    if (!androidBool("canInstallUpdates")) {
        upd_.waitPermission = true;
        upd_.permCheckAt = ImGui::GetTime() + 1.0;
        androidVoid("openInstallPermission");
        return;
    }
    upd_.installerOpened = androidBool("installUpdate");
    if (!upd_.installerOpened) setStatus(tr("Installer startet nicht"));
    return;
#endif
#ifdef _WIN32
    // Skript: warten, bis die App zu ist, ZIP entpacken, Dateien ersetzen, neu starten
    wchar_t exeBuf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exeBuf, MAX_PATH);
    const fs::path exe(exeBuf);
    const fs::path dir = upd_.zip.parent_path();
    auto q = [](const fs::path& p) {  // PowerShell: einfache Anfuehrungszeichen verdoppeln
        std::string s = reinterpret_cast<const char*>(p.u8string().c_str());
        std::string out;
        for (char ch : s) out += ch == '\'' ? std::string("''") : std::string(1, ch);
        return "'" + out + "'";
    };
    std::string ps;
    ps += "$ErrorActionPreference = 'Stop'\r\n";
    ps += "try { Wait-Process -Id " + std::to_string(GetCurrentProcessId()) + " -Timeout 60 -ErrorAction SilentlyContinue } catch {}\r\n";
    ps += "Start-Sleep -Milliseconds 400\r\n";
    ps += "$zip = " + q(upd_.zip) + "; $x = " + q(dir / "neu") + "; $app = " + q(exe.parent_path()) + "; $exe = " + q(exe.filename()) + "\r\n";
    ps += "try {\r\n";
    ps += "  if (Test-Path -LiteralPath $x) { Remove-Item -LiteralPath $x -Recurse -Force }\r\n";
    ps += "  Expand-Archive -LiteralPath $zip -DestinationPath $x -Force\r\n";
    ps += "  $src = $x\r\n";
    ps += "  if (-not (Test-Path -LiteralPath (Join-Path $x 'chessengine_gui.exe'))) {\r\n";
    ps += "    $d = Get-ChildItem -LiteralPath $x -Directory | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'chessengine_gui.exe') } | Select-Object -First 1\r\n";
    ps += "    if ($d) { $src = $d.FullName } else { throw 'chessengine_gui.exe fehlt im Paket' }\r\n";
    ps += "  }\r\n";
    ps += "  Get-ChildItem -LiteralPath $src | ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $app -Recurse -Force }\r\n";
    ps += "  if ($exe -ne 'chessengine_gui.exe') { Copy-Item -LiteralPath (Join-Path $src 'chessengine_gui.exe') -Destination (Join-Path $app $exe) -Force }\r\n";
    ps += "} catch {\r\n";
    ps += "  Add-Type -AssemblyName PresentationFramework\r\n";
    ps += "  [System.Windows.MessageBox]::Show('Update fehlgeschlagen: ' + $_.Exception.Message, 'ChessEngine') | Out-Null\r\n";
    ps += "}\r\n";
    // Testmodus: die neue Version ebenfalls im Testmodus starten (schreibt keine Daten)
    ps += std::string("Start-Process -FilePath (Join-Path $app $exe) -WorkingDirectory $app") +
          (sandbox_ ? " -ArgumentList '--sandbox'" : "") + "\r\n";
    const fs::path script = dir / "update.ps1";
    {
        std::ofstream out(script, std::ios::binary | std::ios::trunc);
        out << "\xEF\xBB\xBF" << ps;  // UTF-8 mit BOM, sonst liest Windows PowerShell Umlaute falsch
        if (!out) {
            setStatus(tr("Update fehlgeschlagen: Skript nicht schreibbar"));
            return;
        }
    }
    std::wstring cmd = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"" + script.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dir.wstring().c_str(), &si, &pi)) {
        setStatus(tr("Update fehlgeschlagen: Installer startet nicht"));
        return;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    saveSettings();
    SDL_Event quit{};
    quit.type = SDL_QUIT;
    SDL_PushEvent(&quit);  // normal beenden (laufende Partie wird gemerkt), das Skript startet neu
#endif
}

void GuiApp::requestUpdateDemo() {
    net::Release r;
    r.tag = "v9.9.0";
    r.version = "9.9.0";
    r.name = "Version 9.9";
    r.pageUrl = std::string("https://github.com/") + net::kUpdateRepo + "/releases";
    r.notes = "## Neu\n- **Sammlungen** für gute Partien\n- Selbstanalyse: erst selbst einschätzen, dann vergleichen\n- Remis werden erklärt";
    upd_.latest = r;
    upd_.status = tr("Version ") + r.version + tr(" ist verfügbar");
    upd_.show = true;
}

void GuiApp::drawUpdateCard() {
    if (!upd_.show || !upd_.latest) return;
    const net::Release& r = *upd_.latest;
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float w = std::min(vp->WorkSize.x - 24 * s, 400 * s);
    const ImVec2 pos(vp->WorkPos.x + vp->WorkSize.x - w - 12 * s, vp->WorkPos.y + (narrow_ ? 60 * s : 68 * s));
    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(ImVec2(w, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, c.surface);
    ImGui::PushStyleColor(ImGuiCol_Border, c.ink);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16 * s, 14 * s));
    ImGui::Begin("##update", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing);
    const float innerW = w - 32 * s;
    ImGui::PushFont(theme_.strong, 17.0f);
    ImGui::TextColored(c.accent, "%s", static_cast<const char*>(icon::download));
    ImGui::SameLine(0, 8 * s);
    ImGui::TextUnformatted((tr("Update verfügbar: ") + r.version).c_str());
    ImGui::PopFont();
    ImGui::TextColored(c.textMuted, "%s", (tr("Du hast ") + std::string(CHESS_VERSION)).c_str());
    const std::string notes = net::plainNotes(r.notes, 420);
    if (!notes.empty()) {
        ImGui::Dummy(ImVec2(0, 2 * s));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerW);
        ImGui::TextUnformatted(notes.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Dummy(ImVec2(0, 4 * s));
    if (upd_.downloading) {
        const long long done = upd_.done->load(), total = upd_.total->load();
        const float frac = total > 0 ? static_cast<float>(static_cast<double>(done) / static_cast<double>(total)) : 0.0f;
        const std::string label = megabytes(done) + (total > 0 ? tr(" von ") + megabytes(total) : std::string());
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, c.accent);
        ImGui::ProgressBar(frac, ImVec2(innerW, 0), label.c_str());
        ImGui::PopStyleColor();
#ifdef __ANDROID__
        ImGui::TextColored(c.textMuted, "%s", tr("Danach öffnet sich die Installation."));
#else
        ImGui::TextColored(c.textMuted, "%s", tr("Danach startet die App neu."));
#endif
    } else if (upd_.waitPermission) {
        // Android, einmalig: Installationen fuer ChessEngine erlauben – danach geht es von selbst weiter
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerW);
        ImGui::TextUnformatted(tr("Einmalig: Erlaube ChessEngine, Apps zu installieren (Schalter „Aus dieser Quelle zulassen“). Danach geht es von selbst weiter."));
        ImGui::PopTextWrapPos();
        ImGui::PushFont(theme_.strong, 0.0f);
        if (primaryButton((std::string(icon::settings) + "  " + tr("Einstellung öffnen")).c_str(), ImVec2(innerW, 40 * s))) {
#ifdef __ANDROID__
            androidVoid("openInstallPermission");
#endif
        }
        ImGui::PopFont();
        if (ImGui::Button(tr("Abbrechen"), ImVec2(innerW, 32 * s))) upd_.waitPermission = false;
    } else if (upd_.installerOpened) {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerW);
        ImGui::TextUnformatted(tr("Tippe im Fenster von Android auf „Installieren“. Danach „Öffnen“ – deine Partien bleiben erhalten."));
        ImGui::PopTextWrapPos();
        if (ImGui::Button((std::string(icon::refresh) + "  " + tr("Installation nochmal öffnen")).c_str(), ImVec2(innerW, 36 * s))) finishUpdate();
        if (ImGui::Button(tr("Später"), ImVec2(innerW, 32 * s))) upd_.show = false;
    } else {
        ImGui::PushFont(theme_.strong, 0.0f);
        if (primaryButton((std::string(icon::download) + "  " + tr("Jetzt aktualisieren")).c_str(), ImVec2(innerW, 40 * s))) beginUpdate();
        ImGui::PopFont();
#ifdef __ANDROID__
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerW);
        ImGui::TextColored(c.textMuted, "%s", tr("Die App lädt das Update selbst und öffnet die Installation – du tippst nur noch auf „Installieren“. Partien und Einstellungen bleiben erhalten."));
        ImGui::PopTextWrapPos();
#else
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerW);
        ImGui::TextColored(c.textMuted, "%s", tr("Die App schließt kurz und startet neu. Partien, Einstellungen und eigene Mods bleiben erhalten."));
        ImGui::PopTextWrapPos();
#endif
        // Breite nach Textlaenge, Rest gleichmaessig
        const char* lbl[3] = {tr("Später"), tr("Überspringen"), tr("Was ist neu?")};
        float need[3], sum = 0;
        for (int i = 0; i < 3; ++i) sum += need[i] = ImGui::CalcTextSize(lbl[i]).x + 2 * ImGui::GetStyle().FramePadding.x;
        const float extra = std::max(0.0f, (innerW - 2 * 6 * s - sum) / 3);
        if (ImGui::Button(lbl[0], ImVec2(need[0] + extra, 32 * s))) upd_.show = false;
        ImGui::SameLine(0, 6 * s);
        if (ImGui::Button(lbl[1], ImVec2(need[1] + extra, 32 * s))) {
            settings_.skippedVersion = r.version;
            saveSettings();
            upd_.show = false;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Diese Version nicht mehr vorschlagen"));
        ImGui::SameLine(0, 6 * s);
        if (ImGui::Button(lbl[2], ImVec2(need[2] + extra, 32 * s)) && !r.pageUrl.empty()) SDL_OpenURL(r.pageUrl.c_str());
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void GuiApp::updateSettingsSection() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    sectionTitle(tr("Updates"));
    ImGui::TextUnformatted((tr("Version ") + std::string(CHESS_VERSION)).c_str());
    if (toggleRow(tr("Beim Start nach Updates suchen"), &settings_.checkUpdates,
                  tr("Fragt GitHub nach einer neuen Version und schlägt sie vor. Es werden keine Daten von dir gesendet.")))
        saveSettings();
    ImGui::BeginDisabled(upd_.checking || upd_.downloading);
    if (ImGui::Button((std::string(icon::sync) + "  " + tr("Jetzt nach Updates suchen")).c_str())) startUpdateCheck(true);
    ImGui::EndDisabled();
    if (upd_.latest && !upd_.show) {
        ImGui::SameLine(0, 8 * s);
        if (primaryButton((std::string(icon::download) + "  " + tr("Update anzeigen")).c_str())) upd_.show = true;
    }
    if (!upd_.status.empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(c.textMuted, "%s", upd_.status.c_str());
        ImGui::PopTextWrapPos();
    }
}

}  // namespace chess::ui
