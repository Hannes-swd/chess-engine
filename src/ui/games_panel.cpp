// Bereich "Partien": gespeicherte Partien wieder oeffnen (zum Nachspielen und Analysieren),
// PGN aus der Zwischenablage einlesen und die aktuelle Partie exportieren.

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "app/environment.hpp"
#include "core/fen.hpp"
#include "core/openings.hpp"
#include "ui/icons.hpp"

#include <SDL.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <fstream>
#include <map>
#include <functional>
#include <sstream>

namespace chess::ui {

namespace fs = std::filesystem;

namespace {

ImVec4 alpha(ImVec4 c, float a) {
    c.w = a;
    return c;
}

std::string readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// "2026-11-26_185514.pgn" -> "26.11. 18:55"; sonst das Datum aus dem Tag ("2026.11.26" -> "26.11.2026")
std::string displayDate(const fs::path& path, const std::string& dateTag) {
    const std::string stem = path.stem().string();
    if (stem.size() >= 15 && stem[4] == '-' && stem[7] == '-' && stem[10] == '_')
        return stem.substr(8, 2) + "." + stem.substr(5, 2) + "." + stem.substr(0, 4) + ", " + stem.substr(11, 2) + ":" +
               stem.substr(13, 2);
    if (dateTag.size() == 10 && dateTag.find('?') == std::string::npos)
        return dateTag.substr(8, 2) + "." + dateTag.substr(5, 2) + "." + dateTag.substr(0, 4);
    return path.stem().string();
}

}  // namespace

void GuiApp::scanSavedGames() {
    gamesScannedAt_ = ImGui::GetTime();
    std::vector<fs::path> files;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(env::gamesDir(), ec))
        if (e.is_regular_file() && e.path().extension() == ".pgn") files.push_back(e.path());
    std::sort(files.begin(), files.end(), std::greater<>());  // Dateinamen sind Zeitstempel: neueste zuerst
    if (files.size() > 300) files.resize(300);

    savedGames_.clear();
    for (const fs::path& path : files) {
        const auto rec = parsePgn(readFile(path));
        if (!rec) continue;
        SavedGame g;
        g.path = path;
        g.white = rec->tag("White");
        g.black = rec->tag("Black");
        g.result = rec->tag("Result");
        g.title = rec->tag("Title");
        g.collection = rec->tag("Collection");
        g.date = displayDate(path, rec->tag("Date"));
        g.moves = static_cast<int>(rec->moves.size() + 1) / 2;
        if (const OpeningMatch m = identifyOpening(rec->moves); m.opening && rec->tag("FEN").empty())
            g.opening = m.opening->name;
        const bool youWhite = g.white == "Du", youBlack = g.black == "Du";
        if (youWhite || youBlack) {
            const Color side = youWhite ? Color::White : Color::Black;
            g.accuracyYou = accuracyFromComments(*rec, side);
            g.countsYou = qualityCountsFromComments(*rec, side);
        }        savedGames_.push_back(std::move(g));
    }
    if (sandbox_ && demoCollection_)
        for (size_t i = 0; i < savedGames_.size() && i < 3; ++i) {
            savedGames_[i].collection = i < 2 ? "Meine besten Partien" : "Taktik";
            savedGames_[i].title = i == 0 ? "Remis nach langem Kampf" : i == 1 ? "Schneller Sieg" : "Damenopfer";
        }
}

bool GuiApp::openPgn(const std::string& text, const fs::path& path) {
    const auto rec = parsePgn(text);
    if (!rec || rec->moves.empty()) {
        setStatus(tr("Keine Partie gefunden"));
        return false;
    }
    try {
        Game g = gameFromPgn(*rec);
        // Zu zweit und ohne Uhr starten, ohne die Auswahl fuer neue Partien zu verlieren
        const int keepProfile = selectedProfile_, keepPreset = tcPreset_;
        selectedProfile_ = -1;
        tcPreset_ = 0;
        startNewGame();
        selectedProfile_ = keepProfile;
        tcPreset_ = keepPreset;

        game_ = std::move(g);
        ++generation_;
        pluginGame_ = false;
        gamePlugins_.clear();
        endSoundGen_ = generation_;  // kein Schlussakkord beim Oeffnen
        loadedTags_ = rec->tags;
        gameTitle_ = rec->tag("Title");
        gameCollection_ = rec->tag("Collection");
        thinkMs_.clear();  // Bedenkzeiten aus [%emt], falls die Datei welche hat
        for (const PlyFact& pf : plyFactsFromComments(*rec)) thinkMs_.push_back(pf.thinkMs);
        savePath_ = path;
        savedGen_ = generation_;  // nicht sofort neu speichern
        ratedGen_ = generation_;  // nie werten
        resultDismissed_ = true;
        flipped_ = rec->tag("Black") == "Du";
        mode_ = Mode::Analysis;
        setStatus(path.empty() ? std::string(tr("Partie aus der Zwischenablage geöffnet"))
                               : tr("Geöffnet: ") + path.filename().string());
        return true;
    } catch (const std::exception& e) {
        setStatus(std::string(tr("Partie nicht lesbar: ")) + e.what());
        return false;
    }
}

void GuiApp::openSavedGame(const fs::path& path) { openPgn(readFile(path), path); }

void GuiApp::pageGames() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    if (ImGui::GetTime() - gamesScannedAt_ > 4.0) scanSavedGames();  // neue Dateien tauchen von selbst auf
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    ImFont* f = ImGui::GetFont();

    const std::string sub = savedGames_.empty()
                                ? std::string(tr("Jede beendete Partie wird hier automatisch abgelegt."))
                                : std::to_string(savedGames_.size()) + tr(" gespeicherte Partien. Klick wählt aus, Doppelklick öffnet die Analyse.");
    PageFrame pf = pageHeader(tr("Partien"), sub);
    const float gap = 16 * s, pad = 16 * s;
    // Handy: Vorschau und Export unter die Liste, sonst rechts daneben
    const float sideW = narrow_ ? pf.W : std::clamp(pf.W * 0.30f, 300 * s, 380 * s);
    const float mainW = narrow_ ? pf.W : pf.W - sideW - gap;
    float y = pf.y;

    // --- Kennzahlen aus deiner Sicht -------------------------------------------------------
    int wins = 0, draws = 0, losses = 0, analysed = 0;
    double accSum = 0;
    std::map<std::string, int> perDay;  // "2026-11-26" -> Anzahl
    for (const SavedGame& g : savedGames_) {
        const bool w = g.white == "Du", b = g.black == "Du";
        if ((w && g.result == "1-0") || (b && g.result == "0-1")) ++wins;
        else if ((w && g.result == "0-1") || (b && g.result == "1-0")) ++losses;
        else if ((w || b) && g.result == "1/2-1/2") ++draws;
        if (g.accuracyYou) accSum += *g.accuracyYou, ++analysed;
        const std::string stem = g.path.stem().string();
        if (stem.size() >= 10 && stem[4] == '-') ++perDay[stem.substr(0, 10)];
    }
    {
        const float th = 86 * s;
        const int tcols = narrow_ ? 3 : 5;  // Handy: 3 + 2 Kacheln
        const float tw = (mainW - (tcols - 1) * 10 * s) / tcols;
        const std::string acc = analysed ? std::to_string(static_cast<int>(std::lround(accSum / analysed))) + " %" : "–";
        const std::string vals[5] = {std::to_string(savedGames_.size()), std::to_string(wins), std::to_string(draws),
                                     std::to_string(losses), acc};
        const char* labels[5] = {tr("Partien"), tr("Siege"), tr("Remis"), tr("Niederlagen"), tr("Genauigkeit")};
        const ImVec4 cols[5] = {c.text, c.qBest, c.textMuted, c.qBlunder, c.text};
        for (int i = 0; i < 5; ++i) {
            const ImVec2 a(pf.x0 + (i % tcols) * (tw + 10 * s), y + (i / tcols) * (th + 10 * s));
            statTile(dl, a, ImVec2(a.x + tw, a.y + th), vals[i], labels[i], cols[i]);
        }
        y += ((5 + tcols - 1) / tcols) * (th + 10 * s) - 10 * s + gap;
    }

    // --- Aktivitaet: die letzten 20 Wochen als Kalender ---------------------------------------
    {
        const int weeks = narrow_ ? 15 : 26;
        const float labelW = 34 * s;
        const float cell = std::min(20 * s, (mainW - 2 * pad - labelW) / weeks - 4 * s);
        const float boxH = pad + 34 * s + 7 * (cell + 4 * s) + pad;
        theme_.box(dl, ImVec2(pf.x0, y), ImVec2(pf.x0 + mainW, y + boxH));
        dl->AddText(sf, 16 * s, ImVec2(pf.x0 + pad, y + pad), Theme::u32(c.text), tr("Aktivität"));
        const std::string total = std::to_string(perDay.size()) + tr(" Tage mit Partien");
        const float tw = f->CalcTextSizeA(14 * s, FLT_MAX, 0.0f, total.c_str()).x;
        dl->AddText(f, 14 * s, ImVec2(pf.x0 + mainW - pad - tw, y + pad + 2 * s), Theme::u32(c.textMuted), total.c_str());
        const float gx = pf.x0 + pad + labelW, gy = y + pad + 34 * s;
        const std::time_t now = std::time(nullptr);
        std::tm today{};
        today = env::localTime(now);
        const int wd = (today.tm_wday + 6) % 7;  // Montag = 0
        const char* dayNames[7] = {tr("Mo"), "", tr("Mi"), "", tr("Fr"), "", ""};
        for (int d = 0; d < 7; ++d)
            if (*dayNames[d]) dl->AddText(f, 12.5f * s, ImVec2(pf.x0 + pad, gy + d * (cell + 4 * s) + 2 * s), Theme::u32(c.textMuted), dayNames[d]);
        for (int w = 0; w < weeks; ++w)
            for (int d = 0; d < 7; ++d) {
                const int back = (weeks - 1 - w) * 7 + (wd - d);
                if (back < 0) continue;  // Zukunft
                const std::time_t t = now - static_cast<std::time_t>(back) * 24 * 3600;
                std::tm tm{};
                tm = env::localTime(t);
                char key[16];
                std::strftime(key, sizeof(key), "%Y-%m-%d", &tm);
                const auto it = perDay.find(key);
                const int n = it == perDay.end() ? 0 : it->second;
                const ImVec2 a(gx + w * (cell + 4 * s), gy + d * (cell + 4 * s)), b(a.x + cell, a.y + cell);
                const float k = n == 0 ? 0.0f : n == 1 ? 0.45f : n == 2 ? 0.7f : 1.0f;
                dl->AddRectFilled(a, b, Theme::u32(n ? alpha(c.accent, k) : c.bg));
                dl->AddRect(a, b, Theme::u32(c.ink, n ? 0.9f : 0.25f), 0.0f, 0, 1.0f * s);
                if (ImGui::IsMouseHoveringRect(a, b)) {
                    char shown[16];
                    std::strftime(shown, sizeof(shown), "%d.%m.%Y", &tm);
                    ImGui::SetTooltip("%s: %d %s", shown, n, n == 1 ? tr("Partie") : tr("Partien"));
                }
                if (tm.tm_mday == 1 || (w == 0 && d == 0)) {  // Monatsanfang beschriften
                    char mon[8];
                    std::strftime(mon, sizeof(mon), "%m/%y", &tm);
                    dl->AddText(f, 12 * s, ImVec2(a.x, gy - 18 * s), Theme::u32(c.textMuted), mon);
                }
            }
        y += boxH + gap;
    }

    // --- Suche und Filter ------------------------------------------------------------------
    const float listTop = y;
    ImGui::SetCursorScreenPos(ImVec2(pf.x0, y));
    const float searchW = narrow_ ? mainW : std::min(mainW * 0.45f, 360 * s);
    ImGui::SetNextItemWidth(searchW);
    ImGui::InputTextWithHint("##gfilter", tr("Suchen: Gegner, Eröffnung, Datum"), gamesFilter_, sizeof(gamesFilter_));
    {
        const char* chips[4] = {tr("Alle"), tr("Siege"), tr("Remis"), tr("Niederlagen")};
        float cx = narrow_ ? pf.x0 : pf.x0 + searchW + 14 * s;
        const float cy = narrow_ ? y + ImGui::GetFrameHeight() + 8 * s : y + 1 * s;
        for (int i = 0; i < 4; ++i) {
            const std::string id = "##rf" + std::to_string(i);
            if (chip(id.c_str(), chips[i], gamesResultFilter_ == i, ImVec2(cx, cy), ImGui::GetFrameHeight() - 2 * s))
                gamesResultFilter_ = i;
            cx += chipWidth(chips[i]) + 8 * s;
        }
    }
    y += ImGui::GetFrameHeight() + 12 * s + (narrow_ ? ImGui::GetFrameHeight() + 8 * s : 0.0f);
    y = collectionChips(pf.x0, mainW, y);  // Sammlungen als Filter (nur wenn es welche gibt)

    std::vector<size_t> shown;
    {
        std::string q = gamesFilter_;
        for (char& ch : q) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        for (size_t i = 0; i < savedGames_.size(); ++i) {
            const SavedGame& g = savedGames_[i];
            if (!gamesCollection_.empty() && g.collection != gamesCollection_) continue;
            if (!q.empty()) {
                std::string hay = g.white + " " + g.black + " " + displayPlayer(g.white) + " " + displayPlayer(g.black) + " " +
                                  g.opening + " " + localizedOpeningName(g.opening, true) + " " + g.date + " " + g.title + " " + g.collection;
                for (char& ch : hay) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                if (hay.find(q) == std::string::npos) continue;
            }
            if (gamesResultFilter_ != 0) {
                const bool w = g.white == "Du", b = g.black == "Du";
                const int r = g.result == "1-0" ? (w ? 1 : b ? -1 : 9) : g.result == "0-1" ? (b ? 1 : w ? -1 : 9)
                              : g.result == "1/2-1/2" && (w || b) ? 0 : 9;
                const int want = gamesResultFilter_ == 1 ? 1 : gamesResultFilter_ == 2 ? 0 : -1;
                if (r != want) continue;
            }
            shown.push_back(i);
        }
    }

    // --- Tabelle ---------------------------------------------------------------------------
    const float rowH = 58 * s;
    const float headH = 34 * s;
    const float tableH = headH + std::max<size_t>(shown.size(), 1) * rowH;
    theme_.box(dl, ImVec2(pf.x0, y), ImVec2(pf.x0 + mainW, y + tableH));
    // Handy: ohne Eroeffnung und Zuege, Datum kurz, Genauigkeit nur als Zahl
    const float colRes = pf.x0 + pad, colPlayers = colRes + (narrow_ ? 60 : 70) * s;
    const float colOpen = narrow_ ? -1 : pf.x0 + mainW * 0.40f, colMoves = narrow_ ? -1 : pf.x0 + mainW * 0.58f;
    const float colAcc = narrow_ ? pf.x0 + mainW * 0.60f : pf.x0 + mainW * 0.65f;
    const float colDate = narrow_ ? pf.x0 + mainW - pad - 10 * 8.2f * s : pf.x0 + mainW - pad - 17 * 8.2f * s;
    auto head = [&](float x, const char* t) {
        if (x >= 0) dl->AddText(sf, 13.5f * s, ImVec2(x, y + 9 * s), Theme::u32(c.textMuted), t);
    };
    head(narrow_ ? -1 : colRes, tr("Ergebnis"));
    head(colPlayers, tr("Spieler"));
    head(colOpen, tr("Eröffnung"));
    head(colMoves, tr("Züge"));
    head(colAcc, narrow_ ? "%" : tr("Genauigkeit"));
    head(colDate, tr("Datum"));
    dl->AddLine(ImVec2(pf.x0, y + headH), ImVec2(pf.x0 + mainW, y + headH), Theme::u32(c.ink), 1.5f * s);
    float ry = y + headH;
    if (savedGames_.empty() || shown.empty())
        dl->AddText(f, 15 * s, ImVec2(colRes, ry + 18 * s), Theme::u32(c.textMuted),
                    savedGames_.empty() ? tr("Noch keine Partien. Spiel eine Partie – sie erscheint danach hier.")
                                        : tr("Keine Partie passt zur Suche."));
    if (selectedGame_.empty() && !savedGames_.empty()) selectedGame_ = savedGames_.front().path;
    for (size_t idx = 0; idx < shown.size(); ++idx) {
        const SavedGame& g = savedGames_[shown[idx]];
        const ImVec2 a(pf.x0 + 1.5f * s, ry), b(pf.x0 + mainW - 1.5f * s, ry + rowH);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(static_cast<int>(shown[idx]));
        const bool clicked = ImGui::InvisibleButton("##g", ImVec2(b.x - a.x, rowH));
        const bool hovered = ImGui::IsItemHovered();
        const bool dbl = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        ImGui::PopID();
        const bool sel = selectedGame_ == g.path;
        // Gewaehlte Zeile ist gelb: dunkle Schrift
        const ImVec4 txt = sel ? c.highlightText : c.text;
        const ImVec4 mut = sel ? ImVec4(c.highlightText.x, c.highlightText.y, c.highlightText.z, 0.7f) : c.textMuted;
        const ImVec4 trackBg = c.bg;
        (void)trackBg;
        if (sel)
            dl->AddRectFilled(a, b, Theme::u32(alpha(c.highlight, 0.8f)));
        else if (hovered)
            dl->AddRectFilled(a, b, Theme::u32(c.surfaceRaised));
        if (idx + 1 < shown.size()) dl->AddLine(ImVec2(a.x, b.y), ImVec2(b.x, b.y), Theme::u32(c.border), 1.0f);
        const float my = ry + rowH * 0.5f;

        // Ergebnis als Kachel, aus deiner Sicht gefaerbt
        const bool youW = g.white == "Du", youB = g.black == "Du";
        ImVec4 tone = c.surfaceRaised;
        std::string res = g.result == "1/2-1/2" ? "½" : g.result.empty() || g.result == "*" ? "–" : g.result;
        if ((youW && g.result == "1-0") || (youB && g.result == "0-1")) tone = c.qBest;
        if ((youW && g.result == "0-1") || (youB && g.result == "1-0")) tone = c.qBlunder;
        const ImVec2 t0(colRes, my - 17 * s), t1(colRes + 52 * s, my + 17 * s);
        theme_.box(dl, t0, t1, tone, 1.0f);
        const ImVec2 rs = hf->CalcTextSizeA(17 * s, FLT_MAX, 0.0f, res.c_str());
        const bool dark = tone.x + tone.y + tone.z < 1.6f;
        dl->AddText(hf, 17 * s, ImVec2((t0.x + t1.x - rs.x) * 0.5f, (t0.y + t1.y - rs.y) * 0.5f),
                    dark ? IM_COL32(255, 255, 255, 255) : Theme::u32(txt), res.c_str());

        auto who = [&](const std::string& name, bool white, float yy) {
            dl->AddCircleFilled(ImVec2(colPlayers + 5 * s, yy), 4.5f * s, Theme::u32(white ? c.whiteFill : c.blackFill));
            dl->AddCircle(ImVec2(colPlayers + 5 * s, yy), 4.5f * s, Theme::u32(c.ink), 0, 1.0f * s);
            dl->AddText(name == "Du" ? sf : f, 14.5f * s, ImVec2(colPlayers + 16 * s, yy - 9 * s),
                        Theme::u32(txt), (name.empty() ? std::string("?") : displayPlayer(name)).c_str());
        };
        dl->PushClipRect(ImVec2(colPlayers, ry), ImVec2((narrow_ ? colAcc : colOpen) - 10 * s, ry + rowH), true);
        if (!g.title.empty()) {
            // Partie aus einer Sammlung: Stern und Name, darunter klein die Spieler
            Theme::glyphCentered(dl, theme_.body, 15 * s, ImVec2(colPlayers + 6 * s, my - 10 * s), Theme::u32(sel ? txt : c.accent),
                                 icon::star);
            dl->AddText(sf, 14.5f * s, ImVec2(colPlayers + 18 * s, my - 19 * s), Theme::u32(txt), g.title.c_str());
            const std::string players = displayPlayer(g.white) + " – " + displayPlayer(g.black);
            dl->AddText(f, 13 * s, ImVec2(colPlayers + 18 * s, my + 3 * s), Theme::u32(mut), players.c_str());
        } else {
            who(g.white, true, my - 10 * s);
            who(g.black, false, my + 10 * s);
        }
        dl->PopClipRect();
        if (!narrow_) {
            dl->PushClipRect(ImVec2(colOpen, ry), ImVec2(colMoves - 10 * s, ry + rowH), true);
            dl->AddText(f, 14.5f * s, ImVec2(colOpen, my - 9 * s), Theme::u32(g.opening.empty() ? c.textMuted : c.text),
                        g.opening.empty() ? "–" : localizedOpeningName(g.opening, english()).c_str());
            dl->PopClipRect();
            dl->AddText(f, 15 * s, ImVec2(colMoves, my - 9 * s), Theme::u32(txt), std::to_string(g.moves).c_str());
        }
        // Genauigkeit als kleiner Balken mit Zahl (Handy: nur die Zahl)
        if (g.accuracyYou && narrow_) {
            dl->AddText(f, 14 * s, ImVec2(colAcc, my - 9 * s), Theme::u32(txt),
                        (std::to_string(static_cast<int>(std::lround(*g.accuracyYou))) + "%").c_str());
        } else if (g.accuracyYou) {
            const float bw = colDate - colAcc - 54 * s;
            const float v = static_cast<float>(std::clamp(*g.accuracyYou, 0.0, 100.0)) / 100.0f;
            const ImVec2 b0(colAcc, my - 4 * s), b1(colAcc + bw, my + 4 * s);
            dl->AddRectFilled(b0, ImVec2(b0.x + bw * v, b1.y),
                              Theme::u32(*g.accuracyYou >= 85 ? c.qBest : *g.accuracyYou >= 70 ? c.qInaccuracy : c.qMistake));
            dl->AddRect(b0, b1, Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
            dl->AddText(f, 14 * s, ImVec2(b1.x + 8 * s, my - 9 * s), Theme::u32(txt),
                        (std::to_string(static_cast<int>(std::lround(*g.accuracyYou))) + "%").c_str());
        } else {
            dl->AddText(f, 15 * s, ImVec2(colAcc, my - 9 * s), Theme::u32(mut), "–");
        }
        dl->AddText(f, 14 * s, ImVec2(colDate, my - 9 * s), Theme::u32(mut), (narrow_ ? g.date.substr(0, 10) : g.date).c_str());
        if (clicked) selectedGame_ = g.path;
        if (clicked && narrow_) openSavedGame(g.path);  // Handy: Antippen oeffnet direkt (kein Doppelklick)
        if (dbl) openSavedGame(g.path);
        ry += rowH;
    }
    y += tableH + gap;

    // --- Rechts: Vorschau der gewaehlten Partie, Import, Export ------------------------------
    {
        const float sx = narrow_ ? pf.x0 : pf.x0 + mainW + gap;
        float sy = narrow_ ? y : pf.y;
        const SavedGame* sel = nullptr;
        for (const SavedGame& g : savedGames_)
            if (g.path == selectedGame_) sel = &g;
        const float board = narrow_ ? std::min(sideW - 2 * pad, 300 * s) : sideW - 2 * pad;
        const float h = pad + board + 120 * s + 52 * s + pad;
        theme_.box(dl, ImVec2(sx, sy), ImVec2(sx + sideW, sy + h));
        if (sel) {
            const std::string key = sel->path.string();
            auto it = gamePosCache_.find(key);
            if (it == gamePosCache_.end()) {
                std::optional<Position> pos;
                if (const auto rec = parsePgn(readFile(sel->path)))
                    try {
                        pos = gameFromPgn(*rec).position();
                    } catch (const std::exception&) {
                    }
                it = gamePosCache_.emplace(key, pos ? *pos : Game().position()).first;
            }
            drawMiniBoard(dl, it->second, ImVec2(sx + pad, sy + pad), board);
            float ty = sy + pad + board + 14 * s;
            // Mit Namen aus einer Sammlung: der Name oben, die Spieler darunter in der Ergebniszeile
            const std::string names = !sel->title.empty() ? sel->title : displayPlayer(sel->white) + "  –  " + displayPlayer(sel->black);
            dl->PushClipRect(ImVec2(sx, sy), ImVec2(sx + sideW - pad, sy + h), true);
            dl->AddText(sf, 17 * s, ImVec2(sx + pad, ty), Theme::u32(c.text), names.c_str());
            ty += 26 * s;
            const std::string res = (sel->result.empty() ? std::string("*") : sel->result) + "   " + std::to_string(sel->moves) +
                                    (sel->moves == 1 ? tr(" Zug") : tr(" Züge"));
            dl->AddText(hf, 18 * s, ImVec2(sx + pad, ty), Theme::u32(c.text), res.c_str());
            ty += 28 * s;
            if (!sel->opening.empty())
                dl->AddText(f, 14.5f * s, ImVec2(sx + pad, ty), Theme::u32(c.textMuted), localizedOpeningName(sel->opening, english()).c_str());
            ty += 22 * s;
            const std::string when = sel->collection.empty() ? sel->date : sel->date + "   " + std::string(icon::star) + " " + sel->collection;
            dl->AddText(f, 14.5f * s, ImVec2(sx + pad, ty), Theme::u32(c.textMuted), when.c_str());
            dl->PopClipRect();
            ImGui::SetCursorScreenPos(ImVec2(sx + pad, sy + h - pad - 46 * s));
            ImGui::PushFont(theme_.strong, 0.0f);
            if (primaryButton((std::string(icon::analysis) + "  " + tr("Öffnen und analysieren")).c_str(), ImVec2(board - 54 * s, 46 * s)))
                openSavedGame(sel->path);
            ImGui::PopFont();
            // Stern: Partie oeffnen und in eine Sammlung legen (oder umbenennen)
            ImGui::SameLine(0, 8 * s);
            ImGui::PushStyleColor(ImGuiCol_Text, sel->collection.empty() ? c.text : c.accent);
            const fs::path selPath = sel->path;
            if (ImGui::Button((std::string(icon::star) + "##collect").c_str(), ImVec2(46 * s, 46 * s))) {
                openSavedGame(selPath);
                openCollectDialog();
            }
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", sel->collection.empty() ? tr("In eine Sammlung legen") : (tr("In „") + sel->collection + "“").c_str());
        } else {
            dl->AddText(f, 15 * s, ImVec2(sx + pad, sy + pad), Theme::u32(c.textMuted), tr("Wähle links eine Partie."));
        }
        sy += h + gap;

        // Import und Ordner
        ImGui::SetCursorScreenPos(ImVec2(sx, sy));
        const float half = (sideW - 8 * s) / 2;
        if (ImGui::Button((std::string(icon::upload) + "  " + tr("PGN einfügen")).c_str(), ImVec2(half, 40 * s))) {
            if (char* clip = SDL_GetClipboardText()) {
                openPgn(clip, {});
                SDL_free(clip);
            }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("PGN aus der Zwischenablage öffnen"));
        ImGui::SameLine(0, 8 * s);
        if (ImGui::Button((std::string(icon::folder) + "  " + tr("Ordner")).c_str(), ImVec2(half, 40 * s))) {
            const std::string url = "file:///" + env::gamesDir().generic_string();
            SDL_OpenURL(url.c_str());
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Ordner im Explorer öffnen"));
        sy += 40 * s + gap;

        // Export der aktuellen Partie
        ImGui::SetCursorScreenPos(ImVec2(sx, sy));
        ImGui::BeginChild("##export", ImVec2(sideW, 330 * s), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
        tabExport();
        ImGui::EndChild();
        y = std::max(y, sy + 330 * s + gap);
    }
    (void)listTop;
    pf.y = y;
    pageEnd(pf);
}
void GuiApp::tabExport() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    sectionTitle(tr("Diese Partie als PGN"));
    std::string pgn = pgnText();
    ImGui::PushStyleColor(ImGuiCol_FrameBg, alpha(c.surfaceRaised, 0.6f));
    ImGui::InputTextMultiline("##pgn", pgn.data(), pgn.size() + 1, ImVec2(-FLT_MIN, 96 * s),
                              ImGuiInputTextFlags_ReadOnly);
    ImGui::PopStyleColor();

    auto ghost = [&](const Icon& i, const char* label, const char* tip) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, alpha(c.accent, 0.16f));
        const bool clicked = ImGui::Button((std::string(i) + "  " + label).c_str());
        ImGui::PopStyleColor(2);
        if (tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
        return clicked;
    };
    if (ghost(icon::copy, tr("Kopieren"), tr("Für lichess.org/paste oder andere Programme"))) {
        ImGui::SetClipboardText(pgn.c_str());
        setStatus(tr("PGN in die Zwischenablage kopiert"));
    }
    ImGui::SameLine(0, 4 * s);
    if (ghost(icon::save, tr("Speichern"), nullptr)) savePgn(false);

    sectionTitle(tr("Stellung (FEN)"));
    std::string fen = toFen(viewedPosition());
    const float btn = 22.0f * s + 2 * ImGui::GetStyle().FramePadding.y;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - btn - ImGui::GetStyle().ItemSpacing.x);
    ImGui::InputText("##fen", fen.data(), fen.size() + 1, ImGuiInputTextFlags_ReadOnly);
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    if (iconButton("##fencopy", icon::copy, tr("FEN der angezeigten Stellung kopieren"))) {
        ImGui::SetClipboardText(fen.c_str());
        setStatus(tr("FEN kopiert"));
    }
    ImGui::PopStyleColor();

    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - btn - ImGui::GetStyle().ItemSpacing.x);
    const bool enter = ImGui::InputTextWithHint("##fenin", tr("FEN einfügen, um von dieser Stellung zu spielen"), fenInput_,
                                                sizeof(fenInput_), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    if ((iconButton("##fenload", icon::start, tr("Stellung laden (Enter)"), false, 0, fenInput_[0] != 0) || enter) &&
        fenInput_[0])
        loadFen(fenInput_);
    ImGui::PopStyleColor();
}

}  // namespace chess::ui
