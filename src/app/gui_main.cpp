// ChessEngine – grafische Oberflaeche (SDL2 + Dear ImGui).

#include "app/environment.hpp"
#include "ui/gui_app.hpp"
#include "ui/theme.hpp"

#include <filesystem>

#include <SDL.h>
#include <backends/imgui_impl_sdl2.h>
#include <backends/imgui_impl_sdlrenderer2.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifdef __ANDROID__
#include <jni.h>

namespace {

namespace fs = std::filesystem;

// Ganze Datei aus dem APK (assets/) lesen; leer, wenn es sie nicht gibt
std::string readAsset(const std::string& name) {
    std::string out;
    if (SDL_RWops* rw = SDL_RWFromFile(name.c_str(), "rb")) {
        const Sint64 size = SDL_RWsize(rw);
        if (size > 0) {
            out.resize(static_cast<size_t>(size));
            SDL_RWread(rw, out.data(), 1, out.size());
        }
        SDL_RWclose(rw);
    }
    return out;
}

// Bots, Plugins und Schriften aus dem APK in einen echten Ordner kopieren (das Programm arbeitet mit Dateien).
// asset_index.txt (beim Bauen erzeugt) listet alle Dateien; nur bei einer neuen App-Version wird neu kopiert.
void extractAssets(const fs::path& to) {
    const std::string index = readAsset("asset_index.txt");
    if (index.empty()) return;
    std::ifstream old(to / "asset_index.txt", std::ios::binary);
    std::stringstream oldText;
    oldText << old.rdbuf();
    if (oldText.str() == index) return;
    std::error_code ec;
    for (const char* dir : {"bots", "plugins", "assets"}) fs::remove_all(to / dir, ec);
    std::istringstream lines(index);
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;  // "#..." = Pruefsumme der Version
        const fs::path target = to / line;
        fs::create_directories(target.parent_path(), ec);
        std::ofstream out(target, std::ios::binary);
        const std::string data = readAsset(line);
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
    }
    std::ofstream(to / "asset_index.txt", std::ios::binary) << index;
}

// Ordner, in dem Android die mitgelieferten nativen Bibliotheken ablegt (dort darf Stockfish laufen)
fs::path nativeLibraryDir() {
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !activity) return {};
    jclass actClass = env->GetObjectClass(activity);
    jmethodID getInfo = env->GetMethodID(actClass, "getApplicationInfo", "()Landroid/content/pm/ApplicationInfo;");
    jobject info = env->CallObjectMethod(activity, getInfo);
    jclass infoClass = env->GetObjectClass(info);
    jfieldID dirField = env->GetFieldID(infoClass, "nativeLibraryDir", "Ljava/lang/String;");
    auto jdir = static_cast<jstring>(env->GetObjectField(info, dirField));
    const char* chars = env->GetStringUTFChars(jdir, nullptr);
    fs::path dir = chars ? chars : "";
    env->ReleaseStringUTFChars(jdir, chars);
    env->DeleteLocalRef(jdir);
    env->DeleteLocalRef(infoClass);
    env->DeleteLocalRef(info);
    env->DeleteLocalRef(actClass);
    env->DeleteLocalRef(activity);
    return dir;
}

}  // namespace
#endif

int main(int argc, char** argv) {
    // Entwickler-Optionen: --screenshot <datei.bmp> [--moves "e4 e5 ..."] [--analyse] [--light]
    const char* screenshot = nullptr;
    std::string demoMoves;
    bool demoAnalyse = false, light = false, dark = false;
    int tab = -1, view = -1, botProfile = -1;
    std::string marks, select, openFile, pluginList;
    int drill = -2, boardTheme = -1, pieceSet = -1, lang = -1, practice = -1;
    float scroll = 0;  // Screenshots: ganze Seiten so weit nach unten scrollen
    bool phone = false;  // Hochformat wie auf dem Handy (--phone am PC zum Testen)
    int sizeW = 0, sizeH = 0;
    std::string texturePack;
    bool newBot = false;
    bool hint = false, editor = false, compact = false;
    int timePreset = -1, assists = -1, previewSteps = -1;
    std::string lanName, lanUrlFile;  // Tests: im WLAN sichtbar unter diesem Namen, Einladungslink in Datei
    bool lanInvite = false, lanGuestWhite = false, sandboxOnly = false, lanAccept = false;
    std::string lanChallenge;
    bool secretRandom = false;
    int selfStage = 0;
    bool collect = false;
    bool hotseat = false;
    bool demoCollection = false;
    bool updateDemo = false;
    bool updateCheck = false;
    std::string updateZip;
    int shotFrames = 0;  // Screenshot fruehestens nach so vielen Bildern (WLAN-Tests brauchen ein paar Sekunden)
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--screenshot" && i + 1 < argc) screenshot = argv[++i];
        else if (a == "--moves" && i + 1 < argc) demoMoves = argv[++i];
        else if (a == "--analyse") demoAnalyse = true;
        else if (a == "--light") light = true;
        else if (a == "--dark") dark = true;
        else if (a == "--tab" && i + 1 < argc) tab = std::atoi(argv[++i]);
        else if (a == "--view" && i + 1 < argc) view = std::atoi(argv[++i]);
        else if (a == "--bot" && i + 1 < argc) botProfile = std::atoi(argv[++i]);
        else if (a == "--marks" && i + 1 < argc) marks = argv[++i];
        else if (a == "--select" && i + 1 < argc) select = argv[++i];
        else if (a == "--hint") hint = true;
        else if (a == "--time" && i + 1 < argc) timePreset = std::atoi(argv[++i]);
        else if (a == "--edit") editor = true;
        else if (a == "--new-bot") newBot = true;
        else if (a == "--assist" && i + 1 < argc) assists = std::atoi(argv[++i]);
        else if (a == "--compact") compact = true;
        else if (a == "--preview" && i + 1 < argc) previewSteps = std::atoi(argv[++i]);
        else if (a == "--open" && i + 1 < argc) openFile = argv[++i];
        else if (a == "--plugins" && i + 1 < argc) pluginList = argv[++i];
        else if (a == "--drill" && i + 1 < argc) drill = std::atoi(argv[++i]);
        else if (a == "--practice" && i + 1 < argc) practice = std::atoi(argv[++i]);
        else if (a == "--board" && i + 1 < argc) boardTheme = std::atoi(argv[++i]);
        else if (a == "--pieces" && i + 1 < argc) pieceSet = std::atoi(argv[++i]);
        else if (a == "--lang" && i + 1 < argc) lang = std::string(argv[++i]) == "en" ? 1 : 0;
        else if (a == "--scroll" && i + 1 < argc) scroll = static_cast<float>(std::atof(argv[++i]));
        else if (a == "--phone") phone = true;
        else if (a == "--pack" && i + 1 < argc) texturePack = argv[++i];
        else if (a == "--size" && i + 1 < argc) { const std::string v = argv[++i]; const size_t xpos = v.find('x'); sizeW = std::atoi(v.c_str()); sizeH = xpos == std::string::npos ? 0 : std::atoi(v.c_str() + xpos + 1); }  // Tests: Fenstergroesse
        else if (a == "--lan" && i + 1 < argc) lanName = argv[++i];
        else if (a == "--lan-invite") lanInvite = true;
        else if (a == "--lan-guest-white") lanGuestWhite = true;
        else if (a == "--lan-challenge" && i + 1 < argc) lanChallenge = argv[++i];
        else if (a == "--lan-accept") lanAccept = true;
        else if (a == "--secret-random") secretRandom = true;
        else if (a == "--self" && i + 1 < argc) selfStage = std::atoi(argv[++i]);  // Selbstanalyse 1..3
        else if (a == "--collect") collect = true;
        else if (a == "--hotseat") hotseat = true;
        else if (a == "--demo-collection") demoCollection = true;
        else if (a == "--update-demo") updateDemo = true;
        else if (a == "--update-check") updateCheck = true;
        else if (a == "--update-from-zip" && i + 1 < argc) updateZip = argv[++i];
        else if (a == "--screenshot-frames" && i + 1 < argc) shotFrames = std::atoi(argv[++i]);
        else if (a == "--lan-url-file" && i + 1 < argc) lanUrlFile = argv[++i];
        else if (a == "--sandbox") sandboxOnly = true;
    }
#ifdef __ANDROID__
    phone = true;
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "Portrait");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    {
        // Programmdateien intern, Partien/Profil im App-Ordner auf dem Speicher (per USB erreichbar)
        const std::filesystem::path internal = SDL_AndroidGetInternalStoragePath();
        chess::env::setAppDir(internal / "app");
        extractAssets(internal / "app");
        std::filesystem::path user = internal;
        if (const char* ext = SDL_AndroidGetExternalStoragePath();
            ext && (SDL_AndroidGetExternalStorageState() & SDL_ANDROID_EXTERNAL_STORAGE_WRITE))
            user = ext;
        chess::env::setUserDir(user / "ChessEngine");
        chess::env::setEngineDir(nativeLibraryDir());
    }
#endif

    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    SDL_SetHint(SDL_HINT_IME_SHOW_UI, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

#ifdef __ANDROID__
    // Android: 160 dpi = Faktor 1 (dp). Ein typisches Handy hat 400-480 dpi -> Faktor 2,5-3
    float ddpi = 160.0f;
    if (SDL_GetDisplayDPI(0, &ddpi, nullptr, nullptr) != 0 || ddpi <= 0) ddpi = 160.0f;
    const float scale = std::max(1.0f, ddpi / 160.0f);
    SDL_Window* window = SDL_CreateWindow("ChessEngine", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 0, 0,
                                          SDL_WINDOW_FULLSCREEN | SDL_WINDOW_ALLOW_HIGHDPI);
#else
    const float scale = std::max(1.0f, ImGui_ImplSDL2_GetContentScaleForDisplay(0));
    // --phone: schmales Hochformat-Fenster (wie ein Handy mit 412 x 900 dp), sonst Desktop
    const int winW = sizeW > 0 ? sizeW : phone ? 412 : 1440, winH = sizeH > 0 ? sizeH : phone ? 900 : 880;
    SDL_Window* window = SDL_CreateWindow("ChessEngine", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                          static_cast<int>(winW * scale), static_cast<int>(winH * scale),
                                          SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
#endif
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
#ifndef __ANDROID__
    if (!phone) SDL_SetWindowMinimumSize(window, static_cast<int>(1000 * scale), static_cast<int>(620 * scale));
#endif
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_PRESENTVSYNC | SDL_RENDERER_ACCELERATED);
    if (!renderer) {
        std::fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // festes Layout, nichts zu speichern

    chess::ui::Theme theme;
    theme.scale = scale;
    theme.dark = dark && !light;  // Hausstil hell; gespeicherte Einstellung gilt danach
    {
        // Icons neben der exe (assets/ wird beim Bauen kopiert), sonst im Projektordner
        const auto dir = chess::env::executableDir();
        auto font = dir / "assets" / "fonts" / "MaterialIcons-Regular.ttf";
        if (!std::filesystem::exists(font)) font = dir / ".." / ".." / "assets" / "fonts" / "MaterialIcons-Regular.ttf";
        theme.loadFonts(font.string());
    }
    theme.apply();

    ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer2_Init(renderer);

    {
        chess::ui::GuiApp app(theme, screenshot != nullptr || sandboxOnly);
        app.setRenderer(renderer);
        if (screenshot) app.setSandbox(true);  // Testlaeufe duerfen nichts speichern (Elo, Partien, Einstellungen)
        if (sandboxOnly) app.setSandbox(true);  // Tests von Hand: nichts speichern, aber normal weiterlaufen
        if (light) app.overrideTheme(false);
        if (dark) app.overrideTheme(true);
        if (compact) app.requestSidebar(false);
        if (previewSteps >= 0) app.requestPreview(previewSteps);
        if (assists >= 0) app.overrideAssists(assists);
        if (botProfile >= 0) app.requestBotGame(botProfile, timePreset);
        if (editor) app.requestEditorOpen();
        if (newBot) app.requestNewBot();
        if (secretRandom) app.requestSecretAutoPick();
        // Plugins zuerst: WLAN-Partie und --moves laufen dann schon mit ihnen
        if (pluginList == "none") app.requestPlugins({}), pluginList.clear();  // ohne Mods
        if (!pluginList.empty()) {
            std::vector<std::string> ids;
            size_t start = 0;
            while (start <= pluginList.size()) {
                const size_t comma = pluginList.find(',', start);
                const std::string id = pluginList.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
                if (!id.empty()) ids.push_back(id);
                if (comma == std::string::npos) break;
                start = comma + 1;
            }
            app.requestPlugins(ids);
        }
        if (hotseat) app.requestHotseat();
        if (demoCollection) app.requestDemoCollection();
        if (!lanName.empty() || lanInvite) app.requestLan(lanName, lanInvite, lanGuestWhite);  // vor --moves: Zuege gehen in die WLAN-Partie
        if (!lanChallenge.empty() || lanAccept) app.requestLanAuto(lanChallenge, lanAccept);
        if (!demoMoves.empty() || demoAnalyse) app.demo(demoMoves, demoAnalyse);
        if (!marks.empty() || !select.empty() || hint) app.demoMarks(marks, select, hint);
        if (boardTheme >= 0) app.requestBoardTheme(boardTheme);
        if (pieceSet >= 0) app.requestPieceSet(pieceSet);
        if (!texturePack.empty()) app.requestTexturePack(texturePack);
        if (lang >= 0) app.requestLanguage(lang);
        if (scroll > 0) app.requestScroll(scroll);
        if (!openFile.empty()) app.requestOpen(openFile);
        if (tab >= 0) app.requestTab(tab);
        if (drill > -2) app.requestDrill(drill);
    if (practice >= 0) app.requestPractice(practice);
        bool lanUrlWritten = false;
        if (view >= 0) app.requestView(view);
        if (selfStage > 0) app.requestSelf(selfStage);
        if (collect) app.requestCollect();
        if (updateDemo) app.requestUpdateCard();
        if (updateCheck) app.requestUpdateCheck();
        if (!updateZip.empty()) app.requestUpdateFromZip(updateZip);
        int frameCount = 0;
        bool running = true;
        while (running) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                ImGui_ImplSDL2_ProcessEvent(&e);
                if (e.type == SDL_QUIT) running = false;
                if (e.type == SDL_APP_WILLENTERBACKGROUND) app.suspend();  // Android kann die App danach beenden
#ifdef __ANDROID__
                // Finger hoch = keine "Maus" mehr ueber dem Bild: sonst bleiben Hover-Farben und Tooltips stehen
                if (e.type == SDL_MOUSEBUTTONUP) io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
#endif
                if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_AC_BACK && !app.handleBack()) running = false;
                if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE &&
                    e.window.windowID == SDL_GetWindowID(window))
                    running = false;
            }
            if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
                SDL_Delay(50);
                continue;
            }

            // Bildschirmtastatur nur zeigen, solange ein Textfeld aktiv ist
            if (io.WantTextInput && !SDL_IsTextInputActive()) SDL_StartTextInput();
            if (!io.WantTextInput && SDL_IsTextInputActive()) SDL_StopTextInput();

            ImGui_ImplSDLRenderer2_NewFrame();
            ImGui_ImplSDL2_NewFrame();
            ImGui::NewFrame();
            app.frame();
            if (!lanUrlFile.empty() && !lanUrlWritten && !app.lanInviteUrl().empty()) {
                std::ofstream(lanUrlFile) << app.lanInviteUrl();
                lanUrlWritten = true;
            }
            ImGui::Render();

            SDL_RenderSetScale(renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
            const ImVec4 bg = theme.p().bg;
            SDL_SetRenderDrawColor(renderer, static_cast<Uint8>(bg.x * 255), static_cast<Uint8>(bg.y * 255),
                                   static_cast<Uint8>(bg.z * 255), 255);
            SDL_RenderClear(renderer);
            ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer);

            // Screenshot, sobald Bot/Analyse fertig sind (spaetestens nach ~20 s)
            ++frameCount;
            if (screenshot && frameCount > std::max(90, shotFrames) && (!app.busy() || frameCount > std::max(1200, shotFrames))) {
                int w = 0, h = 0;
                SDL_GetRendererOutputSize(renderer, &w, &h);
                SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
                if (surf && SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, surf->pixels,
                                                 surf->pitch) == 0)
                    SDL_SaveBMP(surf, screenshot);
                if (surf) SDL_FreeSurface(surf);
                running = false;
            }
            SDL_RenderPresent(renderer);
        }
    }

    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
