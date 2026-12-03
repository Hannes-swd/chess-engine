// Selbstanalyse: erst selbst nachdenken, dann mit Stockfish vergleichen.
//
// Ablauf: Die Engine-Analyse wird versteckt (auch eine, die gerade fertig wird). Du gehst deine Zuege durch
// und schaetzt jeden ein – gut, unsicher oder Fehler. Bei einem Fehler kannst du auf dem Brett ziehen, was
// besser gewesen waere. Danach deckt "Mit Stockfish vergleichen" alles auf und zeigt, welche Fehler du
// selbst gefunden hast, welche du uebersehen hast und wo du dich zu streng warst.

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "core/notation.hpp"
#include "ui/android_bridge.hpp"
#include "ui/icons.hpp"

#include <algorithm>
#include <cmath>

namespace chess::ui {

namespace {

// Ein "echter" Fehler fuer den Vergleich: Fehler, Verpasst, Patzer (Ungenauigkeiten zaehlen als Grauzone)
bool seriousError(MoveQuality q) { return q == MoveQuality::Mistake || q == MoveQuality::Miss || q == MoveQuality::Blunder; }

std::string sanAt(const Game& g, int ply) {
    if (ply < 0 || ply >= g.ply()) return {};
    Position p = g.positionAt(ply);
    return toSan(p, g.moves()[static_cast<size_t>(ply)]);
}

std::string moveNumber(int ply) { return std::to_string(ply / 2 + 1) + (ply % 2 ? "… " : ". "); }

}  // namespace

bool GuiApp::selfMovesOf(int ply) const {
    if (ply < 0 || ply >= game_.ply()) return false;
    if (self_.side < 0) return true;
    return game_.positionAt(ply).sideToMove() == static_cast<Color>(self_.side);
}

int GuiApp::selfFocusPly() const {
    const int p = viewPly() - 1;
    return selfMovesOf(p) ? p : -1;
}

void GuiApp::startSelfAnalysis() {
    if (game_.ply() < 2 || lanActive() || (bot_ && isLive() && !game_.outcome().over())) {
        setStatus(tr("Selbstanalyse geht nach dem Ende der Partie"));
        return;
    }
    SelfAnalysis fresh;
    fresh.active = true;
    if (analysis_) fresh.stash = std::move(analysis_);
    else if (self_.stash) fresh.stash = std::move(self_.stash);
    analysis_.reset();
    // Wessen Zuege? Gegen einen Bot: deine. Geoeffnete Partie: die Seite von "Du". Sonst beide.
    if (bot_) {
        fresh.side = static_cast<int>(opposite(botColor_));
    } else {
        for (const auto& [k, v] : loadedTags_)
            if ((k == "White" || k == "Black") && v == "Du") fresh.side = static_cast<int>(k == "White" ? Color::White : Color::Black);
    }
    self_ = std::move(fresh);
    preview_.reset();
    autoplay_ = false;
    mode_ = Mode::Analysis;
    playTab_ = 1;
    // Beim ersten eigenen Zug beginnen
    for (int p = 0; p < game_.ply(); ++p)
        if (selfMovesOf(p)) {
            setView(p + 1);
            break;
        }
    setStatus(tr("Stockfish ist versteckt – schätz deine Züge selbst ein"));
}

void GuiApp::revealSelfAnalysis() {
    self_.active = false;
    self_.guessing = false;
    self_.revealed = true;
    if (self_.stash) {
        analysis_ = std::move(self_.stash);
        self_.stash.reset();
    } else if (!analysisRunning()) {
        startAnalysis();
    }
}

void GuiApp::panelSelfAnalysis() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const int n = game_.ply();
    ImGui::BeginChild("##self", ImVec2(0, 0), ImGuiChildFlags_None);
    gameEndBar();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    ImFont* f = ImGui::GetFont();
    const float W = ImGui::GetContentRegionAvail().x;

    std::vector<int> mine;
    int marked = 0;
    for (int p = 0; p < n; ++p)
        if (selfMovesOf(p)) {
            mine.push_back(p);
            if (const auto it = self_.marks.find(p); it != self_.marks.end() && it->second.verdict) ++marked;
        }

    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(c.textMuted, "%s",
                       tr("Stockfish ist versteckt. Geh deine Züge durch und schätz jeden selbst ein – erst danach vergleichst du."));
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0, 4 * s));

    // --- Fortschritt -------------------------------------------------------------------------
    {
        const std::string label = std::to_string(marked) + tr(" von ") + std::to_string(mine.size()) + tr(" Zügen eingeschätzt");
        ImGui::TextUnformatted(label.c_str());
        const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + W, a.y + 8 * s);
        dl->AddRectFilled(a, b, Theme::u32(c.bg));
        if (!mine.empty())
            dl->AddRectFilled(a, ImVec2(a.x + W * marked / static_cast<float>(mine.size()), b.y), Theme::u32(c.accent));
        dl->AddRect(a, b, Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
        ImGui::Dummy(ImVec2(W, 14 * s));
    }

    // --- Der aktuelle Zug ----------------------------------------------------------------------
    const int focus = selfFocusPly();
    const ImVec4 verdictCol[4] = {c.textMuted, c.qBest, c.qInaccuracy, c.qBlunder};
    {
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const float pad = 14 * s;
        const float boxH = focus < 0 ? 78 * s : 0.0f;  // ohne Zug: nur ein Hinweis
        if (focus < 0) {
            theme_.box(dl, a, ImVec2(a.x + W, a.y + boxH));
            dl->AddText(f, 14.5f * s, ImVec2(a.x + pad, a.y + pad), Theme::u32(c.textMuted),
                        viewPly() == 0 ? tr("Startstellung – geh zu deinem ersten Zug.") : tr("Zug des Gegners – weiter zu deinem nächsten Zug."));
            ImGui::Dummy(ImVec2(W, boxH + 8 * s));
        } else {
            SelfMark& m = self_.marks[focus];
            const std::string head = moveNumber(focus) + figurine(sanAt(game_, focus));
            ImGui::PushFont(theme_.heading, 26.0f);
            ImGui::TextUnformatted(head.c_str());
            ImGui::PopFont();
            ImGui::TextColored(c.textMuted, "%s", tr("Wie war dieser Zug?"));
            const char* labels[3] = {tr("Gut"), tr("Unsicher"), tr("Fehler")};
            const Icon* glyphs[3] = {&icon::thumbUp, &icon::info, &icon::close};
            const float bw = (W - 2 * 6 * s) / 3;
            ImGui::PushFont(theme_.strong, 0.0f);
            for (int i = 0; i < 3; ++i) {
                if (i) ImGui::SameLine(0, 6 * s);
                const bool on = m.verdict == i + 1;
                if (on) {
                    ImGui::PushStyleColor(ImGuiCol_Button, verdictCol[i + 1]);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, verdictCol[i + 1]);
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
                }
                const std::string lab = std::string(*glyphs[i]) + " " + labels[i] + "##v" + std::to_string(i);
                if (ImGui::Button(lab.c_str(), ImVec2(bw, 40 * s))) {
                    m.verdict = on ? 0 : i + 1;
                    if (m.verdict == 1) m.better.reset(), self_.guessing = false;
                }
                if (on) ImGui::PopStyleColor(3);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s %d", tr("Taste"), i + 1);
            }
            ImGui::PopFont();
            // Bei "unsicher" oder "Fehler": was waere besser gewesen?
            if (m.verdict >= 2) {
                ImGui::Dummy(ImVec2(0, 4 * s));
                if (self_.guessing) {
                    ImGui::PushTextWrapPos(0);
                    ImGui::TextColored(c.accent, "%s  %s", static_cast<const char*>(icon::hint),
                                       tr("Das Brett zeigt die Stellung vor deinem Zug. Zieh, was besser gewesen wäre."));
                    ImGui::PopTextWrapPos();
                    if (ImGui::Button(tr("Abbrechen"))) self_.guessing = false;
                } else if (m.better) {
                    Position p = game_.positionAt(focus);
                    const std::string txt = tr("Dein Vorschlag: ") + figurine(toSan(p, *m.better));
                    ImGui::TextUnformatted(txt.c_str());
                    ImGui::SameLine();
                    if (ImGui::SmallButton(tr("ändern"))) self_.guessing = true;
                    ImGui::SameLine();
                    if (ImGui::SmallButton(tr("löschen"))) m.better.reset();
                } else {
                    if (ImGui::Button((std::string(icon::edit) + "  " + tr("Besseren Zug auf dem Brett zeigen")).c_str(), ImVec2(W, 36 * s)))
                        self_.guessing = true;
                }
            }
            ImGui::Dummy(ImVec2(0, 6 * s));
        }
    }

    // --- Weiter und zurueck (nur ueber deine Zuege) ---------------------------------------------
    {
        int prev = -1, next = -1;
        const int cur = viewPly() - 1;
        for (int p : mine) {
            if (p < cur) prev = p;
            if (p > cur && next < 0) next = p;
        }
        const float bw = (W - 6 * s) / 2;
        ImGui::BeginDisabled(prev < 0);
        if (ImGui::Button((std::string(icon::prev) + " " + tr("Vorheriger")).c_str(), ImVec2(bw, 36 * s))) {
            self_.guessing = false;
            setView(prev + 1);
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0, 6 * s);
        ImGui::BeginDisabled(next < 0);
        if (ImGui::Button((std::string(tr("Nächster")) + " " + std::string(icon::next)).c_str(), ImVec2(bw, 36 * s))) {
            self_.guessing = false;
            setView(next + 1);
        }
        ImGui::EndDisabled();
        // Tasten: 1/2/3 bewerten, Enter = naechster eigener Zug
        if (!ImGui::GetIO().WantTextInput && focus >= 0) {
            for (int i = 0; i < 3; ++i)
                if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_1 + i), false)) {
                    SelfMark& m = self_.marks[focus];
                    m.verdict = i + 1;
                    if (i == 0) m.better.reset();
                }
            if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) && next >= 0) setView(next + 1);
        }
    }
    ImGui::Dummy(ImVec2(0, 8 * s));

    // --- Ueberblick: alle deine Zuege als kleine Kacheln ------------------------------------------
    {
        ImGui::TextColored(c.textMuted, "%s", tr("Deine Züge"));
        const float cell = 34 * s, gap = 5 * s;
        const int per = std::max(1, static_cast<int>((W + gap) / (cell + gap)));
        const ImVec2 o = ImGui::GetCursorScreenPos();
        for (size_t i = 0; i < mine.size(); ++i) {
            const int p = mine[i];
            const ImVec2 a(o.x + (i % per) * (cell + gap), o.y + (i / per) * (cell * 0.8f + gap));
            const ImVec2 b(a.x + cell, a.y + cell * 0.8f);
            const auto it = self_.marks.find(p);
            const int v = it == self_.marks.end() ? 0 : it->second.verdict;
            ImGui::SetCursorScreenPos(a);
            ImGui::PushID(p);
            if (ImGui::InvisibleButton("##mv", ImVec2(cell, cell * 0.8f))) {
                self_.guessing = false;
                setView(p + 1);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", (moveNumber(p) + figurine(sanAt(game_, p))).c_str());
            ImGui::PopID();
            dl->AddRectFilled(a, b, Theme::u32(v ? verdictCol[v] : c.surfaceRaised));
            dl->AddRect(a, b, Theme::u32(c.ink), 0.0f, 0, (p == focus ? 2.5f : 1.0f) * s);
            const std::string num = std::to_string(p / 2 + 1);
            const ImVec2 ts = f->CalcTextSizeA(13 * s, FLT_MAX, 0.0f, num.c_str());
            dl->AddText(f, 13 * s, ImVec2((a.x + b.x - ts.x) * 0.5f, (a.y + b.y - ts.y) * 0.5f),
                        v ? IM_COL32(255, 255, 255, 255) : Theme::u32(c.text), num.c_str());
        }
        const int rows = static_cast<int>((mine.size() + per - 1) / per);
        ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + rows * (cell * 0.8f + gap)));
        ImGui::Dummy(ImVec2(W, 6 * s));
    }

    // --- Aufdecken ------------------------------------------------------------------------------
    ImGui::PushFont(theme_.strong, 0.0f);
    if (primaryButton((std::string(icon::visibility) + "  " + tr("Mit Stockfish vergleichen")).c_str(), ImVec2(W, 46 * s)))
        revealSelfAnalysis();
    ImGui::PopFont();
    if (marked == 0) ImGui::TextColored(c.textMuted, "%s", tr("Tipp: erst ein paar Züge einschätzen."));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    if (ImGui::Button((std::string(icon::close) + "  " + tr("Selbstanalyse beenden")).c_str())) {
        if (self_.stash) analysis_ = std::move(self_.stash);
        self_ = {};
    }
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    (void)hf;
    touchScroll();  // Handy: Wischen scrollt
    ImGui::EndChild();
}

void GuiApp::selfComparison() {
    if (!self_.revealed || !analysis_) return;
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    ImFont* f = ImGui::GetFont();
    const float W = ImGui::GetContentRegionAvail().x;
    const float pad = 14 * s;

    struct Row {
        int ply, verdict;
        MoveQuality q;
        bool agree, guessHit;
        std::optional<Move> better;
    };
    std::vector<Row> rows;
    int marked = 0, agree = 0, errors = 0, found = 0, falseAlarm = 0, guesses = 0, hits = 0;
    for (int p = 0; p < game_.ply(); ++p) {
        if (!selfMovesOf(p)) continue;
        const MoveReview* r = reviewFor(p);
        if (!r) continue;
        const auto it = self_.marks.find(p);
        const SelfMark m = it == self_.marks.end() ? SelfMark{} : it->second;
        const bool err = seriousError(r->quality);
        const bool grey = r->quality == MoveQuality::Inaccuracy;
        if (err) ++errors;
        if (err && m.verdict >= 2) ++found;
        if (m.verdict == 3 && !err && !grey) ++falseAlarm;
        bool ok = false;
        if (m.verdict) {
            ++marked;
            ok = m.verdict == 1 ? !err : m.verdict == 3 ? (err || grey) : true;  // "unsicher" passt immer ein bisschen
            if (ok) ++agree;
        }
        bool hit = false;
        if (m.better) {
            ++guesses;
            hit = *m.better == r->best || (!r->bestLine.empty() && *m.better == r->bestLine.front());
            if (hit) ++hits;
        }
        if (m.verdict || err) rows.push_back({p, m.verdict, r->quality, ok, hit, m.better});
    }

    // --- Kopf: wie gut war deine Einschaetzung? ----------------------------------------------------
    const float boxH = pad + 30 * s + 40 * s + 8 * s + 3 * 22 * s + pad;
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + W, a.y + boxH);
    theme_.box(dl, a, b, c.surfaceRaised, 1.5f);
    dl->AddText(sf, 16 * s, ImVec2(a.x + pad, a.y + pad), Theme::u32(c.text), tr("Deine Einschätzung gegen Stockfish"));
    const int pct = marked ? static_cast<int>(std::lround(100.0 * agree / marked)) : 0;
    const std::string big = marked ? std::to_string(pct) + " %" : "–";
    dl->AddText(hf, 36 * s, ImVec2(a.x + pad, a.y + pad + 26 * s), Theme::u32(pct >= 75 ? c.qBest : pct >= 50 ? c.qInaccuracy : c.qMistake),
                big.c_str());
    const float bx = a.x + pad + hf->CalcTextSizeA(36 * s, FLT_MAX, 0.0f, big.c_str()).x + 12 * s;
    dl->AddText(f, 14 * s, ImVec2(bx, a.y + pad + 40 * s), Theme::u32(c.textMuted),
                marked ? tr("deiner Einschätzungen stimmen") : tr("Du hast keinen Zug eingeschätzt"));
    float ly = a.y + pad + 30 * s + 40 * s + 8 * s;
    auto line = [&](const Icon& g, ImVec4 col, const std::string& text) {
        Theme::glyphCentered(dl, theme_.body, 16 * s, ImVec2(a.x + pad + 8 * s, ly + 9 * s), Theme::u32(col), g);
        dl->AddText(f, 14.5f * s, ImVec2(a.x + pad + 24 * s, ly), Theme::u32(c.text), text.c_str());
        ly += 22 * s;
    };
    line(icon::search, c.qBest, tr("Fehler selbst gefunden: ") + std::to_string(found) + tr(" von ") + std::to_string(errors));
    line(icon::flag, c.qInaccuracy, tr("Zu streng (gute Züge als Fehler): ") + std::to_string(falseAlarm));
    line(icon::hint, c.accent, tr("Besseren Zug getroffen: ") + std::to_string(hits) + tr(" von ") + std::to_string(guesses));
    ImGui::Dummy(ImVec2(W, boxH + 8 * s));

    // --- Zug fuer Zug: nur, wo du etwas gesagt hast oder Stockfish einen Fehler sieht ---------------
    const char* verdictName[4] = {tr("nicht eingeschätzt"), tr("gut"), tr("unsicher"), tr("Fehler")};
    for (const Row& r : rows) {
        const MoveReview* rv = reviewFor(r.ply);
        // Zwei Zeilen: oben Zug und Urteil von Stockfish, unten deine Einschaetzung und dein Vorschlag
        const float rowH = 56 * s;
        const ImVec2 r0 = ImGui::GetCursorScreenPos(), r1(r0.x + W, r0.y + rowH);
        ImGui::PushID(r.ply + 5000);
        if (ImGui::InvisibleButton("##cmp", ImVec2(W, rowH))) setView(r.ply + 1);
        const bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        const bool here = viewPly() == r.ply + 1;
        if (here || hov) dl->AddRectFilled(r0, r1, Theme::u32(here ? c.surfaceRaised : c.bg));
        dl->AddLine(ImVec2(r0.x, r1.y), ImVec2(r1.x, r1.y), Theme::u32(c.border), 1.0f);
        // Haken oder Kreuz: stimmt deine Einschaetzung?
        const ImVec4 mark = r.verdict == 0 ? c.textMuted : r.agree ? c.qBest : c.qBlunder;
        Theme::glyphCentered(dl, theme_.body, 18 * s, ImVec2(r0.x + 14 * s, r0.y + 19 * s), Theme::u32(mark),
                             r.verdict == 0 ? icon::circleOutline : r.agree ? icon::checkPlain : icon::close);
        dl->PushClipRect(r0, r1, true);
        const std::string mv = moveNumber(r.ply) + figurine(rv ? rv->san : sanAt(game_, r.ply));
        dl->AddText(sf, 15 * s, ImVec2(r0.x + 32 * s, r0.y + 9 * s), Theme::u32(c.text), mv.c_str());
        const float vx = r0.x + 32 * s + sf->CalcTextSizeA(15 * s, FLT_MAX, 0.0f, mv.c_str()).x + 10 * s;
        dl->AddText(sf, 14 * s, ImVec2(vx, r0.y + 10 * s), Theme::u32(theme_.quality(r.q)), tr(qualityName(r.q)).c_str());
        std::string sub = std::string(tr("Du: ")) + verdictName[r.verdict];
        if (rv && r.better) {
            Position p = game_.positionAt(r.ply);
            sub += std::string("  ·  ") + tr("Vorschlag ") + figurine(toSan(p, *r.better)) + (r.guessHit ? tr(" – richtig!") : "");
        }
        if (rv && !r.guessHit && !rv->bestSan.empty() && (r.better || isError(r.q)))
            sub += std::string("  ·  ") + tr("besser ") + figurine(rv->bestSan);
        dl->AddText(f, 13.5f * s, ImVec2(r0.x + 32 * s, r0.y + 32 * s), Theme::u32(r.guessHit ? c.qBest : c.textMuted), sub.c_str());
        dl->PopClipRect();
    }
    ImGui::Dummy(ImVec2(0, 6 * s));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    if (ImGui::Button((std::string(icon::close) + "  " + tr("Vergleich ausblenden")).c_str())) self_.revealed = false;
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0, 8 * s));
}

void GuiApp::selfAnalysisButtons() {
    const float s = theme_.scale;
    const float W = ImGui::GetContentRegionAvail().x;
    auto share = [&] {
        // Android: Teilen-Menue (WhatsApp, Mail, Lichess ...); sonst die PGN in die Zwischenablage
        const std::string pgn = pgnText();
        const std::string subject = tr("Schachpartie: ") + playerName(Color::White) + " – " + playerName(Color::Black);
        if (!android::shareText(subject, pgn)) {
            ImGui::SetClipboardText(pgn.c_str());
            setStatus(tr("PGN kopiert – z. B. für lichess.org/paste"));
        }
    };
    if (narrow_) {
        // Handy: drei Felder mit Symbol und kurzer Beschriftung (wie die Leiste unter dem Brett)
        const Palette& c = theme_.p();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImFont* f = ImGui::GetFont();
        const float h = 52 * s, gap = 6 * s, cw = (W - 2 * gap) / 3;
        const ImVec2 o = ImGui::GetCursorScreenPos();
        auto cell = [&](int i, const char* id, const char* glyph, const char* label, bool enabled, bool on) {
            const ImVec2 a(o.x + i * (cw + gap), o.y), b(a.x + cw, a.y + h);
            ImGui::SetCursorScreenPos(a);
            ImGui::BeginDisabled(!enabled);
            const bool clicked = ImGui::InvisibleButton(id, ImVec2(cw, h));
            const bool pressed = ImGui::IsItemActive();
            ImGui::EndDisabled();
            theme_.box(dl, a, b, pressed ? c.surfaceRaised : c.surface, 1.5f);
            const ImU32 ink = !enabled ? Theme::u32(c.textMuted, 0.45f) : on ? Theme::u32(c.accent) : Theme::u32(c.text);
            Theme::glyphCentered(dl, theme_.body, 22 * s, ImVec2((a.x + b.x) * 0.5f, a.y + 18 * s), ink, glyph);
            dl->PushClipRect(a, b, true);
            const ImVec2 ts = f->CalcTextSizeA(12 * s, FLT_MAX, 0.0f, label);
            dl->AddText(f, 12 * s, ImVec2(std::max(a.x + 4 * s, (a.x + b.x - ts.x) * 0.5f), a.y + 34 * s), ink, label);
            dl->PopClipRect();
            return clicked && enabled;
        };
        if (cell(0, "##selfbtn", icon::psychology, tr("Selbstanalyse"), game_.ply() >= 2, false)) startSelfAnalysis();
        const bool in = !gameCollection_.empty();
        if (cell(1, "##collbtn", icon::star, in ? gameCollection_.c_str() : tr("Sammlung"), canCollect(), in)) openCollectDialog();
        if (cell(2, "##sharebtn", icon::share, android::available() ? tr("Teilen") : tr("PGN kopieren"), game_.ply() > 0, false)) share();
        ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + h + 6 * s));
        ImGui::Dummy(ImVec2(W, 0));
        return;
    }
    const float bw = (W - 6 * s) / 2;
    ImGui::BeginDisabled(game_.ply() < 2);
    if (ImGui::Button((std::string(icon::psychology) + "  " + tr("Selbstanalyse")).c_str(), ImVec2(bw, 38 * s))) startSelfAnalysis();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Erst selbst einschätzen, wo du Fehler gemacht hast – dann mit Stockfish vergleichen"));
    ImGui::EndDisabled();
    ImGui::SameLine(0, 6 * s);
    ImGui::BeginDisabled(!canCollect());
    const bool in = !gameCollection_.empty();
    if (ImGui::Button((std::string(icon::star) + "  " + (in ? gameCollection_ : std::string(tr("In Sammlung")))).c_str(), ImVec2(bw, 38 * s)))
        openCollectDialog();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Gute Partie mit Namen in eine Sammlung legen"));
    ImGui::EndDisabled();
    ImGui::Dummy(ImVec2(0, 4 * s));
}

}  // namespace chess::ui
