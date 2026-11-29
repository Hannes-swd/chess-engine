// Startseite: schnell eine Partie beginnen, die naechste Aufgabe, eine Eroeffnung zum Ueben,
// die letzte Partie, die Aufgabe des Tages, ein passender Gegner und die letzten Partien.

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "app/environment.hpp"
#include "core/fen.hpp"
#include "core/notation.hpp"
#include "core/pgn.hpp"
#include "core/openings.hpp"
#include "ui/gui_internal.hpp"
#include "ui/icons.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <set>
#include <sstream>

namespace chess::ui {

using detail::kTimePresetCount;
using detail::kTimePresets;

namespace {

ImVec4 alpha(ImVec4 c, float a) {
    c.w = a;
    return c;
}

// "2026-11-27" fuer heute bzw. n Tage zurueck
std::string dayString(int daysBack) {
    const std::time_t t = std::time(nullptr) - static_cast<std::time_t>(daysBack) * 24 * 3600;
    std::tm tm{};
    tm = env::localTime(t);
    char buf[16];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tm);
    return buf;
}

int dayNumber() { return static_cast<int>(std::time(nullptr) / (24 * 3600)); }

}  // namespace

// Einfache Startseite: drei grosse Wege – Gegen Bots, Mehrspieler, Ueben. Laeuft eine Partie, steht
// "Weiterspielen" darueber. Alles andere (Partien, Statistik, Mods ...) liegt in der Navigation.
void GuiApp::drawHomeSimple() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    if (ImGui::GetTime() - gamesScannedAt_ > 4.0) scanSavedGames();
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    ImFont* f = ImGui::GetFont();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    int streak = 0;  // Tage in Folge mit einer gespeicherten Partie
    {
        std::set<std::string> days;
        for (const SavedGame& g : savedGames_) {
            const std::string stem = g.path.stem().string();
            if (stem.size() >= 10) days.insert(stem.substr(0, 10));
        }
        const int start = days.count(dayString(0)) ? 0 : 1;
        while (days.count(dayString(start + streak))) ++streak;
    }
    std::string sub = "Elo " + std::to_string(player_.rating);
    if (streak > 0) sub += ", " + std::to_string(streak) + (streak == 1 ? tr(" Tag in Folge") : tr(" Tage in Folge"));
    PageFrame pf = pageHeader(tr("Willkommen zurück"), sub, 1100.0f);
    const float gap = 16 * s;
    float y = pf.y;

    // Weiterspielen: laufende Partie oder die vom letzten Mal
    if (gameInProgress() || !resumeText_.empty()) {
        const float h = 64 * s;
        const ImVec2 a(pf.x0, y), b(pf.x0 + pf.W, y + h);
        ImGui::SetCursorScreenPos(a);
        const bool clicked = ImGui::InvisibleButton("##resume", ImVec2(pf.W, h));
        const bool hovered = ImGui::IsItemHovered();
        theme_.box(dl, a, b, hovered ? c.highlight : c.accent, 2.0f);
        Theme::glyphCentered(dl, theme_.body, 28 * s, ImVec2(a.x + 34 * s, a.y + h * 0.5f), Theme::u32(hovered ? c.highlightText : c.accentText), icon::start);
        const std::string t1 = gameInProgress() ? std::string(tr("Weiterspielen")) : std::string(tr("Partie fortsetzen"));
        const std::string t2 = gameInProgress() ? playerName(Color::White) + " – " + playerName(Color::Black) : resumeInfo_;
        dl->AddText(sf, 19 * s, ImVec2(a.x + 64 * s, a.y + 10 * s), Theme::u32(c.accentText), t1.c_str());
        dl->AddText(f, 14 * s, ImVec2(a.x + 64 * s, a.y + 36 * s), Theme::u32(c.accentText, 0.8f), t2.c_str());
        if (clicked) {
            if (!gameInProgress()) resumeGame();
            mode_ = Mode::Play;
            playTab_ = 1;
        }
        y += h + gap;
    }

    // Die drei Wege
    const size_t due = duePuzzles(training_, static_cast<long long>(std::time(nullptr))).size();
    struct Tile {
        const Icon* glyph;
        const char* title;
        std::string text;
        Mode mode;
    };
    const Tile tiles[3] = {
        {&icon::bot, tr("Gegen Bots"), tr("Gegner antippen – und los. Vom Einsteiger bis Stockfish."), Mode::Bots},
        {&icon::people, tr("Mehrspieler"), tr("Zu zweit an einem Gerät oder mit Freunden im WLAN."), Mode::Lan},
        {&icon::bolt, tr("Üben"),
         due > 0 ? std::to_string(due) + tr(" Aufgaben aus deinen Fehlern warten. Dazu Taktik, Eröffnungen, Endspiele.")
                 : std::string(tr("Aufgaben, Taktik, Eröffnungen und Endspiele.")),
         Mode::Practice},
    };
    const bool stack = narrow_ || pf.W < 760 * s;
    const float tw = stack ? pf.W : (pf.W - 2 * gap) / 3;
    const float th = stack ? 132 * s : 260 * s;
    for (int i = 0; i < 3; ++i) {
        const Tile& t = tiles[i];
        const ImVec2 a(pf.x0 + (stack ? 0 : i * (tw + gap)), y + (stack ? i * (th + gap) : 0));
        const ImVec2 b(a.x + tw, a.y + th);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        const bool clicked = ImGui::InvisibleButton("##tile", ImVec2(tw, th));
        const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemActive();
        ImGui::PopID();
        // Kachel mit Tinten-Schatten wie eine Karteikarte
        dl->AddRectFilled(ImVec2(a.x + 5 * s, a.y + 5 * s), ImVec2(b.x + 5 * s, b.y + 5 * s), Theme::u32(c.ink));
        theme_.box(dl, a, b, hovered ? c.highlight : c.surface, 2.0f);
        const ImVec4 txt = hovered ? c.highlightText : c.text;
        if (stack) {
            Theme::glyphCentered(dl, theme_.body, 44 * s, ImVec2(a.x + 46 * s, a.y + th * 0.5f), Theme::u32(c.accent), *t.glyph);
            dl->AddText(hf, 26 * s, ImVec2(a.x + 92 * s, a.y + 20 * s), Theme::u32(txt), t.title);
            dl->AddText(f, 15 * s, ImVec2(a.x + 92 * s, a.y + 60 * s), Theme::u32(txt, 0.8f), t.text.c_str(), nullptr,
                        tw - 108 * s);
        } else {
            Theme::glyphCentered(dl, theme_.body, 64 * s, ImVec2(a.x + 52 * s, a.y + 62 * s), Theme::u32(c.accent), *t.glyph);
            dl->AddText(hf, 32 * s, ImVec2(a.x + 24 * s, a.y + 118 * s), Theme::u32(txt), t.title);
            dl->AddText(f, 16 * s, ImVec2(a.x + 24 * s, a.y + 166 * s), Theme::u32(txt, 0.8f), t.text.c_str(), nullptr,
                        tw - 48 * s);
        }
        if (clicked) {
            if (t.mode == Mode::Practice) {
                practice_.kind = PracticeKind::None;
                drill_.reset();
            }
            if (t.mode == Mode::Lan) lanView_ = 0;
            mode_ = t.mode;
        }
    }
    y += stack ? 3 * (th + gap) : th + gap;
    pf.y = y;
    pageEnd(pf);
}

void GuiApp::drawHome() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    if (ImGui::GetTime() - gamesScannedAt_ > 4.0) scanSavedGames();
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();

    // Serie: an wie vielen Tagen in Folge (bis heute oder gestern) gespielt wurde
    int streak = 0;
    {
        std::set<std::string> days;
        for (const SavedGame& g : savedGames_) {
            const std::string stem = g.path.stem().string();
            if (stem.size() >= 10) days.insert(stem.substr(0, 10));
        }
        const int start = days.count(dayString(0)) ? 0 : 1;
        while (days.count(dayString(start + streak))) ++streak;
    }
    const std::string sub = "Elo " + std::to_string(player_.rating) + "   " +
                            (player_.games ? std::to_string(player_.wins) + tr(" Siege, ") + std::to_string(player_.draws) +
                                                 tr(" Remis, ") + std::to_string(player_.losses) + tr(" Niederlagen gegen Bots")
                                           : std::string(tr("Noch keine gewertete Partie – such dir unten einen Gegner aus.")));
    PageFrame pf = pageHeader(tr("Willkommen zurück"), sub, 1180.0f);
    const float W = pf.W;
    const float x0 = pf.x0;
    const float gap = 14 * s;
    const float pad = 16 * s;
    const float sideW = std::clamp(W * 0.25f, 240 * s, 300 * s);  // rechte Spalte (Aufgabe des Tages)
    ImDrawList* dl = ImGui::GetWindowDrawList();

    auto panel = [&](ImVec2 a, ImVec2 b) { theme_.box(dl, a, b); };
    auto title = [&](ImVec2 at, const char* text) { dl->AddText(sf, 17 * s, at, Theme::u32(c.text), text); };

    // Serie rechts im Kopfband: grosse Zahl mit Flamme
    {
        const float bandTop = pf.y - 26 * s - 124 * s;
        const std::string n = std::to_string(streak);
        const char* label = streak == 1 ? tr("Tag in Folge") : tr("Tage in Folge");
        const ImVec2 ns = hf->CalcTextSizeA(48 * s, FLT_MAX, 0.0f, n.c_str());
        const ImVec2 ls = ImGui::GetFont()->CalcTextSizeA(15 * s, FLT_MAX, 0.0f, label);
        const float bx = x0 + W - std::max(ns.x + 40 * s, ls.x);
        Theme::glyphCentered(dl, theme_.body, 36 * s, ImVec2(bx + 14 * s, bandTop + 50 * s), Theme::u32(c.highlightText), icon::fire);
        dl->AddText(hf, 48 * s, ImVec2(bx + 36 * s, bandTop + 22 * s), Theme::u32(c.highlightText), n.c_str());
        dl->AddText(ImGui::GetFont(), 15 * s, ImVec2(x0 + W - ls.x, bandTop + 82 * s), Theme::u32(c.highlightText, 0.78f), label);
        if (ImGui::IsMouseHoveringRect(ImVec2(bx, bandTop), ImVec2(x0 + W, bandTop + 124 * s)))
            ImGui::SetTooltip("%s", tr("Tage hintereinander mit mindestens einer gespeicherten Partie"));
    }
    float y = pf.y;

    // --- Reihe 1: Spielen + drei Karten -------------------------------------------------------
    const float playW = 250 * s;
    const float cardsW = W - playW - 3 * gap - 2 * pad;
    const float cardW = cardsW / 3;
    const float board = cardW - 2 * 12 * s;
    const float rowH = pad + board + 12 * s + 62 * s + 50 * s;
    panel(ImVec2(x0, y), ImVec2(x0 + W, y + rowH));
    {
        // Spielen
        const float px = x0 + pad;
        float py = y + pad;
        title(ImVec2(px, py), tr("Spielen"));
        py += 30 * s;
        homePlayButtons(px, py, playW, y + rowH - pad - py, 17.0f);
    }

    // Eine Karte: Brett oben, darunter Symbol + Zeile, unten ein Knopf
    auto card = [&](int idx, const Position* pos, const Icon& glyph, const std::string& line1, const std::string& line2,
                    const char* button, bool enabled) {
        const float cx = x0 + pad + playW + gap + idx * (cardW + gap / 2);
        const float cy = y + pad;
        const ImVec2 b0(cx + 12 * s, cy);
        if (pos) {
            drawMiniBoard(dl, *pos, b0, board);
        } else {
            dl->AddRectFilled(b0, ImVec2(b0.x + board, b0.y + board), Theme::u32(c.surfaceRaised), 0.0f);
            Theme::glyphCentered(dl, theme_.body, board * 0.3f, ImVec2(b0.x + board * 0.5f, b0.y + board * 0.5f),
                                 Theme::u32(c.textMuted, 0.5f), glyph);
        }
        float ty = cy + board + 12 * s;
        Theme::glyphCentered(dl, theme_.body, 24 * s, ImVec2(b0.x + 12 * s, ty + 12 * s), Theme::u32(c.accent), glyph);
        dl->PushClipRect(ImVec2(b0.x, ty), ImVec2(b0.x + board, ty + 60 * s), true);
        dl->AddText(sf, 16 * s, ImVec2(b0.x + 32 * s, ty + 2 * s), Theme::u32(c.text), line1.c_str());
        dl->AddText(ImGui::GetFont(), 14.5f * s, ImVec2(b0.x + 32 * s, ty + 24 * s), Theme::u32(c.textMuted), line2.c_str());
        dl->PopClipRect();
        ty += 62 * s;
        ImGui::SetCursorScreenPos(ImVec2(b0.x, ty));
        ImGui::BeginDisabled(!enabled);
        ImGui::PushID(idx);
        const bool clicked = ImGui::Button(tr(button), ImVec2(board, 40 * s));
        ImGui::PopID();
        ImGui::EndDisabled();
        return clicked;
    };

    // Karte 1: naechste Aufgabe
    {
        const auto due = duePuzzles(training_, static_cast<long long>(std::time(nullptr)));
        std::optional<Position> pos;
        int next = -1;
        if (!training_.puzzles.empty()) {
            next = due.empty() ? 0 : static_cast<int>(due.front());
            try {
                pos = fromFen(PieceRegistry::standard(), training_.puzzles[static_cast<size_t>(next)].fen);
            } catch (const std::exception&) {
            }
        }
        const std::string l1 = std::to_string(due.size()) + (due.size() == 1 ? tr(" Aufgabe fällig") : tr(" Aufgaben fällig"));
        const std::string l2 = training_.puzzles.empty() ? tr("Entstehen aus deinen Fehlern")
                                                         : tr(training_.puzzles[static_cast<size_t>(next)].theme);
        if (card(0, pos ? &*pos : nullptr, icon::training, l1, l2, "Aufgaben lösen", !training_.puzzles.empty())) {
            mode_ = Mode::Training;
            trainTab_ = 0;
            startPuzzle();
        }
    }
    // Karte 2: Eroeffnung des Tages (wechselt taeglich)
    {
        std::vector<size_t> pool;
        for (size_t i = 0; i < openings().size(); ++i)
            if (openings()[i].moves.size() >= 6) pool.push_back(i);
        const size_t pick = pool[static_cast<size_t>(dayNumber()) % pool.size()];
        const Opening& o = openings()[pick];
        Position pos = Game().position();
        for (const std::string& san : o.moves)
            if (auto m = parseMove(pos, san)) pos.makeMove(*m);
        const auto runs = training_.openingRuns.find(o.name);
        const std::string l2 = runs == training_.openingRuns.end()
                                   ? std::string(tr("Eröffnung des Tages"))
                                   : std::to_string(runs->second) + tr("× geübt");
        if (card(1, &pos, icon::book, o.displayName(english()), l2, "Üben", true)) {
            mode_ = Mode::Training;
            trainTab_ = 1;
            startOpeningDrill(pick);
        }
    }
    // Karte 3: letzte Partie
    {
        const SavedGame* last = savedGames_.empty() ? nullptr : &savedGames_.front();
        if (last && homeLastPath_ != last->path) {
            homeLastPath_ = last->path;
            homeLastPos_.reset();
            std::ifstream in(last->path, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            if (const auto rec = parsePgn(ss.str()))
                try {
                    homeLastPos_ = gameFromPgn(*rec).position();
                } catch (const std::exception&) {
                }
        }
        std::string l1 = tr("Noch keine Partie"), l2;
        if (last) {
            const bool youWhite = last->white == "Du";
            l1 = std::string(tr("gegen ")) + displayPlayer(youWhite ? last->black : last->white);
            const bool win = (youWhite && last->result == "1-0") || (last->black == "Du" && last->result == "0-1");
            const bool loss = (youWhite && last->result == "0-1") || (last->black == "Du" && last->result == "1-0");
            l2 = std::string(win ? tr("Gewonnen") : loss ? tr("Verloren") : last->result == "1/2-1/2" ? tr("Remis") : "") +
                 (last->accuracyYou ? "   " + std::to_string(static_cast<int>(std::lround(*last->accuracyYou))) + " %" : "");
        }
        if (card(2, homeLastPos_ ? &*homeLastPos_ : nullptr, icon::history, l1, l2, "Partie ansehen", last != nullptr))
            openSavedGame(last->path);
    }
    y += rowH + gap;

    // --- Reihe 2: links empfohlener Gegner + letzte Partien, rechts Aufgabe des Tages --------------
    const float leftW = W - sideW - gap;
    const float rowTop = y;

    // Empfohlener Gegner: der Bot mit der Elo am naechsten an deiner
    {
        int best = -1, bestDiff = 1 << 30;
        for (size_t i = 0; i < profiles_.size(); ++i) {
            const int d = std::abs(estimatedBotElo(profiles_[i], stockfish_ != nullptr) - player_.rating);
            if (d < bestDiff) best = static_cast<int>(i), bestDiff = d;
        }
        const float h = 96 * s;
        panel(ImVec2(x0, y), ImVec2(x0 + leftW, y + h));
        title(ImVec2(x0 + pad, y + pad), tr("Empfohlener Gegner"));
        if (best >= 0) {
            const BotProfile& p = profiles_[static_cast<size_t>(best)];
            const float r = 22 * s;
            drawBotAvatar(dl, ImVec2(x0 + pad + r, y + pad + 28 * s + r * 0.6f), r, &p);
            const float tx = x0 + pad + 2 * r + 14 * s;
            const std::string name = p.displayName(english()) + "   " + std::to_string(estimatedBotElo(p, stockfish_ != nullptr));
            dl->AddText(sf, 16 * s, ImVec2(tx, y + pad + 28 * s), Theme::u32(c.text), name.c_str());
            const int win = eloDelta(player_.rating, estimatedBotElo(p, stockfish_ != nullptr), 1.0, player_.games);
            const std::string hint = std::string(tr("Ähnlich stark wie du – ein Sieg bringt etwa +")) + std::to_string(win);
            dl->AddText(ImGui::GetFont(), 14.5f * s, ImVec2(tx, y + pad + 50 * s), Theme::u32(c.textMuted), hint.c_str());
            ImGui::SetCursorScreenPos(ImVec2(x0 + leftW - pad - 150 * s, y + pad + 26 * s));
            ImGui::PushFont(theme_.strong, 0.0f);
            if (primaryButton(tr("Herausfordern"), ImVec2(150 * s, 40 * s))) {
                selectedProfile_ = best;
                startNewGame();
                mode_ = Mode::Play;
                playTab_ = 1;
            }
            ImGui::PopFont();
        }
        y += h + gap;
    }

    // Letzte Partien als Tabelle
    {
        const size_t rows = std::min<size_t>(savedGames_.size(), 8);
        const float rowH2 = 40 * s;
        const float h = pad + 30 * s + 26 * s + std::max<size_t>(rows, 1) * rowH2 + pad;
        panel(ImVec2(x0, y), ImVec2(x0 + leftW, y + h));
        title(ImVec2(x0 + pad, y + pad), tr("Letzte Partien"));
        float ty = y + pad + 32 * s;
        const float colPlayers = x0 + pad, colResult = x0 + leftW * 0.50f, colAcc = x0 + leftW * 0.62f,
                    colMoves = x0 + leftW * 0.74f, colDate = x0 + leftW * 0.83f;
        ImFont* f = ImGui::GetFont();
        auto head = [&](float x, const char* t) { dl->AddText(f, 13.5f * s, ImVec2(x, ty), Theme::u32(c.textMuted), t); };
        head(colPlayers, tr("Spieler"));
        head(colResult, tr("Ergebnis"));
        head(colAcc, tr("Genauigkeit"));
        head(colMoves, tr("Züge"));
        head(colDate, tr("Datum"));
        ty += 24 * s;
        dl->AddLine(ImVec2(x0 + pad, ty), ImVec2(x0 + leftW - pad, ty), Theme::u32(c.border));
        if (rows == 0)
            dl->AddText(f, 15 * s, ImVec2(colPlayers, ty + 12 * s), Theme::u32(c.textMuted),
                        tr("Noch keine gespeicherten Partien."));
        for (size_t i = 0; i < rows; ++i) {
            const SavedGame& g = savedGames_[i];
            const float ry = ty + i * rowH2;
            ImGui::SetCursorScreenPos(ImVec2(x0 + pad, ry));
            ImGui::PushID(static_cast<int>(500 + i));
            const bool clicked = ImGui::InvisibleButton("##hist", ImVec2(leftW - 2 * pad, rowH2));
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            if (hovered) {
                dl->AddRectFilled(ImVec2(x0 + pad - 6 * s, ry), ImVec2(x0 + leftW - pad + 6 * s, ry + rowH2),
                                  Theme::u32(c.surfaceRaised), 0.0f);
                ImGui::SetTooltip("%s", tr("Öffnen und analysieren"));
            }
            const float my = ry + rowH2 * 0.5f;
            // Spieler: Farbscheibe + Name, du hervorgehoben
            auto who = [&](const std::string& name, bool white, float yy) {
                dl->AddCircleFilled(ImVec2(colPlayers + 5 * s, yy), 4.5f * s, Theme::u32(white ? c.whiteFill : c.blackFill));
                dl->AddCircle(ImVec2(colPlayers + 5 * s, yy), 4.5f * s, Theme::u32(c.ink), 0, 1.2f * s);
                dl->AddText(name == "Du" ? sf : f, 14.5f * s, ImVec2(colPlayers + 16 * s, yy - 9 * s),
                            Theme::u32(name == "Du" ? c.text : c.textMuted), displayPlayer(name).c_str());
            };
            who(g.white, true, my - 9 * s);
            who(g.black, false, my + 9 * s);
            const bool youW = g.white == "Du", youB = g.black == "Du";
            ImVec4 tone = c.textMuted;
            if ((youW && g.result == "1-0") || (youB && g.result == "0-1")) tone = c.qBest;
            if ((youW && g.result == "0-1") || (youB && g.result == "1-0")) tone = c.qBlunder;
            const std::string res = g.result == "1/2-1/2" ? "½–½" : g.result.empty() ? "–" : g.result;
            dl->AddText(hf, 17 * s, ImVec2(colResult, my - 10 * s), Theme::u32(tone), res.c_str());
            const std::string acc = g.accuracyYou ? std::to_string(static_cast<int>(std::lround(*g.accuracyYou))) + " %" : "–";
            dl->AddText(f, 15 * s, ImVec2(colAcc, my - 9 * s), Theme::u32(c.text), acc.c_str());
            dl->AddText(f, 15 * s, ImVec2(colMoves, my - 9 * s), Theme::u32(c.text), std::to_string(g.moves).c_str());
            dl->AddText(f, 15 * s, ImVec2(colDate, my - 9 * s), Theme::u32(c.textMuted), g.date.substr(0, 10).c_str());
            if (clicked) openSavedGame(g.path);
        }
        y += h + gap;
    }

    // Rechts: Aufgabe des Tages (aus deinen eigenen Aufgaben, wechselt taeglich)
    {
        const float sx = x0 + leftW + gap;
        const float sb = sideW - 2 * pad;
        const float h = pad + 30 * s + sb + 70 * s + 50 * s;
        panel(ImVec2(sx, rowTop), ImVec2(sx + sideW, rowTop + h));
        title(ImVec2(sx + pad, rowTop + pad), tr("Aufgabe des Tages"));
        const float by = rowTop + pad + 30 * s;
        if (training_.puzzles.empty()) {
            dl->AddRectFilled(ImVec2(sx + pad, by), ImVec2(sx + pad + sb, by + sb), Theme::u32(c.surfaceRaised), 0.0f);
            dl->AddText(ImGui::GetFont(), 15 * s, ImVec2(sx + pad, by + sb + 12 * s), Theme::u32(c.textMuted),
                        tr("Spiel und analysiere eine Partie –"), nullptr);
            dl->AddText(ImGui::GetFont(), 15 * s, ImVec2(sx + pad, by + sb + 32 * s), Theme::u32(c.textMuted),
                        tr("deine Fehler werden zu Aufgaben."));
        } else {
            const size_t idx = static_cast<size_t>(dayNumber()) % training_.puzzles.size();
            const Puzzle& pz = training_.puzzles[idx];
            try {
                Position pos = fromFen(PieceRegistry::standard(), pz.fen);
                drawMiniBoard(dl, pos, ImVec2(sx + pad, by), sb);
                const std::string side = pos.sideToMove() == Color::White ? tr("Weiß am Zug") : tr("Schwarz am Zug");
                dl->AddText(sf, 16 * s, ImVec2(sx + pad, by + sb + 12 * s), Theme::u32(c.text), side.c_str());
                dl->PushClipRect(ImVec2(sx + pad, by + sb), ImVec2(sx + sideW - pad, by + sb + 70 * s), true);
                dl->AddText(ImGui::GetFont(), 14.5f * s, ImVec2(sx + pad, by + sb + 34 * s), Theme::u32(c.textMuted),
                            displaySource(pz.source).c_str());
                dl->PopClipRect();
            } catch (const std::exception&) {
            }
            ImGui::SetCursorScreenPos(ImVec2(sx + pad, by + sb + 70 * s));
            ImGui::PushFont(theme_.strong, 0.0f);
            if (primaryButton(tr("Aufgabe des Tages lösen"), ImVec2(sb, 42 * s))) {
                mode_ = Mode::Training;
                trainTab_ = 0;
                startPuzzle(static_cast<int>(idx));
            }
            ImGui::PopFont();
        }
        y = std::max(y, rowTop + h + gap);
    }

    // Platz fuer das Scrollen reservieren
    ImGui::SetCursorScreenPos(ImVec2(x0, y));
    ImGui::Dummy(ImVec2(W, 10 * s));
}

}  // namespace chess::ui
