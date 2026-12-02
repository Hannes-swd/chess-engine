// Analyse-Bericht: Bewertungskurve, Genauigkeit, Vorteilsverteilung, Zugkategorien und
// ein Coach, der jeden Zug erklaert und die bessere Fortsetzung auf dem Brett vorspielt.

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "core/notation.hpp"
#include "ui/icons.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace chess::ui {

namespace {

std::string decimal(double v, int digits = 1) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.*f", digits, v);
    std::string s = buf;
    if (!english()) std::replace(s.begin(), s.end(), '.', ',');
    return s;
}

ImVec4 alpha(ImVec4 c, float a) {
    c.w = a;
    return c;
}

constexpr MoveQuality kOrder[] = {MoveQuality::Brilliant,  MoveQuality::Great,   MoveQuality::Best,
                                  MoveQuality::Excellent,  MoveQuality::Good,    MoveQuality::Inaccuracy,
                                  MoveQuality::Mistake,    MoveQuality::Miss,    MoveQuality::Blunder,
                                  MoveQuality::Forced};

}  // namespace

// ===========================================================================
// Variante ansehen
// ===========================================================================

void GuiApp::startPreview(const Position& base, std::vector<Move> moves, std::string title) {
    if (moves.empty()) return;
    preview_.emplace(Preview{base, base, std::move(moves), 0, std::move(title)});
    setPreviewIndex(1);  // ersten Zug gleich zeigen
    board_.cancel();
}

void GuiApp::setPreviewIndex(int index) {
    if (!preview_) return;
    Preview& p = *preview_;
    index = std::clamp(index, 0, static_cast<int>(p.moves.size()));
    p.current = p.base;
    for (int i = 0; i < index; ++i) {
        const auto legal = p.current.legalMoves();
        if (std::find(legal.begin(), legal.end(), p.moves[static_cast<size_t>(i)]) == legal.end()) {
            index = i;
            break;
        }
        p.current.makeMove(p.moves[static_cast<size_t>(i)]);
    }
    p.index = index;
}

void GuiApp::drawPreviewBanner(ImVec2 min, ImVec2 max) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    Preview& p = *preview_;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(min, max, Theme::u32(c.accent, 0.16f), 0.0f);
    dl->AddRect(min, max, Theme::u32(c.accent, 0.55f), 0.0f);

    const float btn = 22.0f * s + 2 * ImGui::GetStyle().FramePadding.y;
    const float y = (min.y + max.y - btn) * 0.5f;
    ImGui::SetCursorScreenPos(ImVec2(max.x - 3 * btn - 12 * s, y));
    if (iconButton("##pvprev", icon::prev, tr("Zug zurück (←)"), false, 0, p.index > 0)) setPreviewIndex(p.index - 1);
    ImGui::SameLine(0, 2 * s);
    if (iconButton("##pvnext", icon::next, tr("Zug vor (→)"), false, 0, p.index < static_cast<int>(p.moves.size())))
        setPreviewIndex(p.index + 1);
    ImGui::SameLine(0, 2 * s);
    const bool close = iconButton("##pvclose", icon::close, tr("Zurück zur Partie (Esc)"));

    ImFont* f = theme_.strong ? theme_.strong : ImGui::GetFont();
    const float fs = ImGui::GetFontSize();
    const std::string label = p.title + "   " + std::to_string(p.index) + " / " + std::to_string(p.moves.size());
    const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, label.c_str());
    Theme::glyphCentered(dl, ImGui::GetFont(), 22 * s, ImVec2(min.x + 22 * s, (min.y + max.y) * 0.5f),
                         Theme::u32(c.accent), icon::replay);
    dl->AddText(f, fs, ImVec2(min.x + 40 * s, (min.y + max.y - ts.y) * 0.5f), Theme::u32(c.text), label.c_str());
    if (close) preview_.reset();
}

// ===========================================================================
// Coach: der angezeigte Zug in Worten, passend zu den Pfeilen auf dem Brett
// ===========================================================================

// Farben der Erklaer-Pfeile: 0 dein Zug (Fehler), 1 besser, 2 was der Gegner jetzt droht
ImU32 GuiApp::coachArrowColor(int kind) const {
    const Palette& c = theme_.p();
    switch (kind) {
        case 0: return Theme::u32(c.qBlunder, 0.85f);
        case 1: return Theme::u32(c.qBest, 0.90f);
        default: return Theme::u32(BoardView::annotationColor(2), 0.85f);
    }
}

void GuiApp::drawCoachCard() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const int idx = viewPly() - 1;
    const MoveReview* r = reviewFor(idx);
    if (!r) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(c.textMuted, "%s", tr("Klick in die Kurve oder blättere mit ← → durch die Züge. Hier steht dann, was der Zug bewirkt."));
        ImGui::PopTextWrapPos();
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* f = ImGui::GetFont();
    ImFont* sf = theme_.strong ? theme_.strong : f;
    ImFont* hf = theme_.heading ? theme_.heading : sf;
    const bool en = language() == Language::English && !r->headlineEn.empty();
    const bool error = isError(r->quality);
    const ImVec4 qc = theme_.quality(r->quality);
    const float w = ImGui::GetContentRegionAvail().x, pad = 12 * s, inner = w - 2 * pad - 6 * s;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();

    // Inhalt: Kategorie in Worten, Zug, Erklaerung, Pfeil-Legende, Gewinnchance
    const std::string kind = tr(qualityName(r->quality));
    const std::string move = figurine(moveLabel(idx));
    const std::string text = en && !r->explanationEn.empty() ? r->explanationEn : r->explanation;
    struct Row {
        ImU32 col;
        std::string label;
    };
    std::vector<Row> rows;
    if (error) {
        rows.push_back({coachArrowColor(0), std::string(tr("Gespielt: ")) + figurine(r->san)});
        if (r->best.valid() && !r->bestSan.empty()) rows.push_back({coachArrowColor(1), std::string(tr("Besser war: ")) + figurine(r->bestSan)});
    }
    if (!r->threatLineSan.empty())
        rows.push_back({coachArrowColor(2), std::string(error ? tr("Das droht jetzt: ") : tr("Danach kommt: ")) +
                                                figurine(r->threatLineSan.front())});
    const std::string chance = std::string(tr("Gewinnchance ")) + playerName(r->mover) + ": " + decimal(r->winBefore, 0) +
                               " % → " + decimal(r->winAfter, 0) + " %";

    const float textH = f->CalcTextSizeA(15 * s, FLT_MAX, inner, text.c_str()).y;
    const float rowH = 24 * s;
    const float h = pad + 30 * s + 8 * s + textH + 10 * s + rows.size() * rowH + 22 * s + pad;

    // Karte mit farbigem Rand links in der Farbe der Kategorie
    theme_.box(dl, p0, ImVec2(p0.x + w, p0.y + h), c.surface);
    dl->AddRectFilled(ImVec2(p0.x, p0.y), ImVec2(p0.x + 6 * s, p0.y + h), Theme::u32(qc));
    const float x = p0.x + 6 * s + pad;
    float y = p0.y + pad;
    // Kategorie als Schild mit Wort statt nur Zeichen
    const float rad = 13 * s;
    theme_.qualityBadge(dl, r->quality, ImVec2(x + rad, y + 15 * s), rad);
    const ImVec2 ks = hf->CalcTextSizeA(20 * s, FLT_MAX, 0.0f, kind.c_str());
    dl->AddText(hf, 20 * s, ImVec2(x + 2 * rad + 10 * s, y + 15 * s - ks.y * 0.5f), Theme::u32(qc), kind.c_str());
    const ImVec2 ms = sf->CalcTextSizeA(16 * s, FLT_MAX, 0.0f, move.c_str());
    dl->AddText(sf, 16 * s, ImVec2(p0.x + w - pad - ms.x, y + 15 * s - ms.y * 0.5f), Theme::u32(c.text), move.c_str());
    y += 30 * s + 8 * s;
    dl->AddText(f, 15 * s, ImVec2(x, y), Theme::u32(c.text), text.c_str(), nullptr, inner);
    y += textH + 10 * s;
    // Legende: kleiner Pfeil in der Farbe wie auf dem Brett
    for (const Row& row : rows) {
        const float my = y + rowH * 0.5f;
        dl->AddLine(ImVec2(x, my), ImVec2(x + 18 * s, my), row.col, 4 * s);
        dl->AddTriangleFilled(ImVec2(x + 26 * s, my), ImVec2(x + 16 * s, my - 6 * s), ImVec2(x + 16 * s, my + 6 * s), row.col);
        dl->AddText(sf, 15 * s, ImVec2(x + 36 * s, my - 9 * s), Theme::u32(c.text), row.label.c_str());
        y += rowH;
    }
    dl->AddText(f, 13.5f * s, ImVec2(x, y + 4 * s), Theme::u32(c.textMuted), chance.c_str());
    ImGui::Dummy(ImVec2(w, h + 6 * s));

    // Aktionen: Varianten auf dem Brett durchspielen
    const bool wasBest = r->quality == MoveQuality::Best || r->quality == MoveQuality::Brilliant ||
                         r->quality == MoveQuality::Great || r->quality == MoveQuality::Forced;
    const std::string bestLabel = std::string(icon::replay) + tr("  Besseren Zug zeigen");
    const std::string replyLabel = std::string(wasBest ? icon::forward : icon::threat) + "  " +
                                   (wasBest ? tr("Fortsetzung zeigen") : tr("Antwort des Gegners"));
    const float padX = 2 * ImGui::GetStyle().FramePadding.x;
    if (!wasBest && !r->bestLine.empty()) {
        if (primaryButton(bestLabel.c_str()))
            startPreview(game_.positionAt(idx), r->bestLine, tr("Besser war ") + figurine(r->bestSan));
        // zweiter Knopf daneben nur, wenn beide in die Breite passen
        const float both = ImGui::CalcTextSize(bestLabel.c_str()).x + ImGui::CalcTextSize(replyLabel.c_str()).x + 2 * padX +
                           ImGui::GetStyle().ItemSpacing.x;
        if (both < w) ImGui::SameLine();
    }
    if (!r->threatLine.empty()) {
        if (ImGui::Button(replyLabel.c_str()))
            startPreview(game_.positionAt(idx + 1), r->threatLine,
                         wasBest ? tr("Fortsetzung nach ") + figurine(r->san) : tr("Antwort auf ") + figurine(r->san));
    }
}

// ===========================================================================
// Bewertungskurve
// ===========================================================================

void GuiApp::drawEvalGraph(float height) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const GameAnalysis& a = *analysis_;
    const int points = static_cast<int>(a.whiteEvals.size());
    if (points < 2) return;

    const float width = ImGui::GetContentRegionAvail().x;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##graph", ImVec2(width, height));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p1(p0.x + width, p0.y + height);

    auto xAt = [&](int k) { return p0.x + width * k / static_cast<float>(points - 1); };
    auto yAt = [&](int k) {
        return p0.y + height * (1.0f - static_cast<float>(winChance(a.whiteEvals[static_cast<size_t>(k)])) / 100.0f);
    };

    // Schwarz oben, Weiss waechst von unten: je hoeher die helle Flaeche, desto besser fuer Weiss.
    // Eine einzige Flaeche (statt vieler Vierecke), damit keine Naehte sichtbar sind.
    dl->AddRectFilled(p0, p1, Theme::u32(c.blackFill), 0.0f);
    std::vector<ImVec2> area;
    area.reserve(static_cast<size_t>(points) + 2);
    area.emplace_back(p0.x, p1.y);
    for (int k = 0; k < points; ++k) area.emplace_back(xAt(k), yAt(k));
    area.emplace_back(p1.x, p1.y);
    dl->AddConcavePolyFilled(area.data(), static_cast<int>(area.size()), Theme::u32(c.whiteFill, 0.92f));
    dl->AddPolyline(area.data() + 1, points, Theme::u32(c.textMuted, 0.8f), ImDrawFlags_None, 1.2f * s);
    dl->AddLine(ImVec2(p0.x, (p0.y + p1.y) * 0.5f), ImVec2(p1.x, (p0.y + p1.y) * 0.5f), Theme::u32(c.textMuted, 0.45f),
                1.0f * s);

    // Aktuelle Stellung
    const int current = std::clamp(viewPly(), 0, points - 1);
    dl->AddLine(ImVec2(xAt(current), p0.y), ImVec2(xAt(current), p1.y), Theme::u32(c.accent), 2.0f * s);

    // Markierungen: besonders gute und schlechte Zuege
    for (const MoveReview& r : a.moves) {
        const MoveQuality q = r.quality;
        if (!(isError(q) || q == MoveQuality::Brilliant || q == MoveQuality::Great)) continue;
        const int k = r.ply + 1;
        if (k >= points) continue;
        const ImVec2 ctr(xAt(k), yAt(k));
        dl->AddCircleFilled(ctr, 5.0f * s, Theme::u32(theme_.quality(q)));
        dl->AddCircle(ctr, 5.0f * s, Theme::u32(c.surface), 0, 1.5f * s);
    }
    dl->AddRect(p0, p1, Theme::u32(c.ink), 0.0f, 0, 1.5f * s);

    // Hover: naechste Stellung finden, Tooltip, Klick springt hin
    if (hovered) {
        const float mx = ImGui::GetIO().MousePos.x;
        const int k = std::clamp(static_cast<int>(std::lround((mx - p0.x) / width * (points - 1))), 0, points - 1);
        dl->AddLine(ImVec2(xAt(k), p0.y), ImVec2(xAt(k), p1.y), Theme::u32(c.textMuted, 0.7f), 1.0f * s);
        std::string tip = k == 0 ? std::string(tr("Startstellung")) : figurine(moveLabel(k - 1));
        tip += "\n" + a.whiteEvals[static_cast<size_t>(k)].toString();
        if (k > 0 && k - 1 < static_cast<int>(a.moves.size()))
            tip += "   " + tr(qualityName(a.moves[static_cast<size_t>(k - 1)].quality));
        ImGui::SetTooltip("%s", tip.c_str());
        if (clicked) {
            preview_.reset();
            setView(k);
        }
    }
}

// ===========================================================================
// Bericht
// ===========================================================================

// ===========================================================================
// Zeitraffer: wichtige Momente
// ===========================================================================

std::vector<int> GuiApp::keyMoments() const {
    std::vector<int> out;
    if (!analysis_) return out;
    const GameAnalysis& a = *analysis_;
    for (const MoveReview& r : a.moves) {
        const MoveQuality q = r.quality;
        bool key = q == MoveQuality::Brilliant || q == MoveQuality::Great || q == MoveQuality::Mistake ||
                   q == MoveQuality::Miss || q == MoveQuality::Blunder;
        // Grosser Umschwung der Gewinnchance (auch ohne Fehler-Etikett, z. B. nach einer Folge kleiner Ungenauigkeiten)
        if (!key && r.ply + 1 < static_cast<int>(a.whiteEvals.size()))
            key = std::abs(winChance(a.whiteEvals[static_cast<size_t>(r.ply + 1)]) - winChance(a.whiteEvals[static_cast<size_t>(r.ply)])) >= 15.0;
        if (key && r.ply + 1 <= game_.ply()) out.push_back(r.ply + 1);
    }
    if (game_.outcome().over() && game_.ply() > 0 && (out.empty() || out.back() != game_.ply())) out.push_back(game_.ply());
    return out;
}

void GuiApp::startTimelapse() {
    const std::vector<int> keys = keyMoments();
    int target = -1;
    for (int k : keys)
        if (k > viewPly()) {
            target = k;
            break;
        }
    if (target < 0) {  // am Ende: von vorne
        setView(0);
        target = keys.empty() ? game_.ply() : keys.front();
    }
    preview_.reset();
    const int steps = std::max(1, target - viewPly());
    autoplay_ = true;
    autoplayTarget_ = target;
    autoplayStep_ = std::clamp(2.5 / steps, 0.08, 0.35);  // ein Abschnitt dauert etwa 2,5 Sekunden
    autoplayAt_ = ImGui::GetTime() + 0.12;
}

void GuiApp::tabAnalysis() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const int n = game_.ply();
    ImGui::BeginChild("##ana", ImVec2(0, 0), ImGuiChildFlags_None);

    if (n == 0) {
        ImGui::Dummy(ImVec2(0, 16 * s));
        Theme::glyphCentered(ImGui::GetWindowDrawList(), ImGui::GetFont(), 40 * s,
                             ImGui::GetCursorScreenPos() + ImVec2(20 * s, 20 * s), Theme::u32(c.textMuted), icon::chart);
        ImGui::Dummy(ImVec2(0, 48 * s));
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(tr("Spiel eine Partie. Danach siehst du hier jeden Zug bewertet und erklärt."));
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
        return;
    }

    // Beendete Partie: Ergebnis, Warum, Revanche (Handy: eine Zeile)
    gameEndBar();
    // Selbstanalyse und Sammlung; Handy: erst unter der Kurve, damit der Coach oben Platz hat
    const bool buttonsLate = narrow_ && analysis_.has_value();
    if (!buttonsLate) selfAnalysisButtons();
    selfComparison();

    auto runControls = [&]() {
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::SliderInt("##depth", &analysisDepth_, 4, 24, tr("Suchtiefe %d"));
        ImGui::BeginDisabled(engineBusy());
        ImGui::PushFont(theme_.strong, 0.0f);
        if (primaryButton((std::string(icon::analysis) + "  " + (analysis_ ? tr("Neu analysieren") : tr("Partie analysieren"))).c_str(),
                          ImVec2(-FLT_MIN, 42 * s)))
            startAnalysis();
        ImGui::PopFont();
        ImGui::EndDisabled();
    };

    if (analysisRunning()) {
        const int done = progressDone_->load(), total = std::max(1, progressTotal_->load());
        ImGui::TextUnformatted(tr("Stockfish bewertet jede Stellung …"));
        const std::string label = tr("Stellung ") + std::to_string(done) + tr(" von ") + std::to_string(total);
        ImGui::ProgressBar(static_cast<float>(done) / total, ImVec2(-FLT_MIN, 0), label.c_str());
        if (ImGui::Button((std::string(icon::stop) + tr("  Abbrechen")).c_str())) analysisStop_->store(true);
        if (!analysis_) {
            ImGui::EndChild();
            return;
        }
    } else if (!analysis_) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(
            tr("Jeder Zug wird mit dem besten Zug verglichen, eingestuft und erklärt – von brillant bis Patzer. Du siehst, wer wann besser stand, und kannst die bessere Fortsetzung auf dem Brett durchspielen."));
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0, 6 * s));
        runControls();
        ImGui::EndChild();
        return;
    }

    const GameAnalysis& a = *analysis_;
    if (analysisPly_ < n)
        ImGui::TextColored(c.qInaccuracy, tr("%d neue Züge seit der Analyse"), n - analysisPly_);

    // --- Zug fuer Zug: der Coach, ganz oben (gehoert zu den Pfeilen auf dem Brett) ----------
    drawCoachCard();
    ImGui::Dummy(ImVec2(0, 6 * s));

    // --- Bewertungskurve --------------------------------------------------------
    drawEvalGraph(118 * s);
    // Darunter, auf derselben Zeitachse: Zug-Streifen, Material, Bedenkzeit
    drawMoveStrip(12 * s);
    if (buttonsLate) {
        ImGui::Dummy(ImVec2(0, 6 * s));
        selfAnalysisButtons();
    }

    // --- Zeitraffer ------------------------------------------------------------------
    {
        const std::vector<int> keys = keyMoments();
        int at = -1;  // Nummer des Moments, auf dem die Ansicht gerade steht
        for (size_t i = 0; i < keys.size(); ++i)
            if (keys[i] == viewPly()) at = static_cast<int>(i);
        const bool atEnd = keys.empty() || viewPly() >= keys.back();
        const bool running = autoplay_ && autoplayTarget_ >= 0;
        ImGui::Dummy(ImVec2(0, 2 * s));
        ImGui::PushFont(theme_.strong, 0.0f);
        const std::string label = std::string(running ? icon::fastForward : atEnd ? icon::replay : icon::fastForward) + "  " +
                                  (running ? tr("Spult vor …") : atEnd ? tr("Zeitraffer von vorne") : tr("Zum nächsten wichtigen Moment"));
        if (primaryButton(label.c_str(), ImVec2(-FLT_MIN, 40 * s)) && !running) startTimelapse();
        ImGui::PopFont();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tr("Spult schnell über ruhige Züge und hält bei Fehlern, starken Zügen und Wendepunkten an (Leertaste)"));
        std::string info;
        if (keys.empty())
            info = tr("Keine besonderen Momente – eine ruhige Partie.");
        else if (at >= 0)
            info = tr("Moment ") + std::to_string(at + 1) + tr(" von ") + std::to_string(keys.size());
        else
            info = std::to_string(keys.size()) + tr(" wichtige Momente – Leertaste springt zum nächsten");
        ImGui::TextColored(at >= 0 ? c.text : c.textMuted, "%s", info.c_str());
        // Aus Fehlern lernen: die eigenen Fehler dieser Partie gleich nachspielen
        if (usesStandardRules(game_)) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
            if (ImGui::Button((std::string(icon::replay) + tr("  Eigene Fehler dieser Partie üben")).c_str())) startRetry();
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", tr("Jede Stellung vor einem Fehler noch einmal: Findest du jetzt den besseren Zug?"));
        }
    }
    {
        ImGui::PushFont(nullptr, 13.0f);
        ImGui::TextColored(c.textMuted, "%s", tr("Material"));
        ImGui::PopFont();
        drawMaterialCurve(40 * s);
        if (hasThinkTimes()) {
            ImGui::PushFont(nullptr, 13.0f);
            ImGui::TextColored(c.textMuted, "%s", tr("Bedenkzeit je Zug"));
            ImGui::PopFont();
            drawThinkTimes(40 * s);
        }
    }
    ImGui::Dummy(ImVec2(0, 4 * s));

    // --- Genauigkeit ------------------------------------------------------------
    const float half = ImGui::GetContentRegionAvail().x * 0.5f;
    const ImVec2 accPos = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < 2; ++i) {
        const Color side = i == 0 ? Color::White : Color::Black;
        const PlayerSummary& ps = a.summary(side);
        const float x = accPos.x + i * half;
        const ImVec2 disc(x + 8 * s, accPos.y + 12 * s);
        dl->AddCircleFilled(disc, 7 * s, Theme::u32(side == Color::White ? c.whiteFill : c.blackFill));
        dl->AddCircle(disc, 7 * s, Theme::u32(c.ink), 0, 1.3f * s);
        dl->AddText(theme_.strong, ImGui::GetFontSize(), ImVec2(x + 22 * s, accPos.y + 1 * s), Theme::u32(c.text),
                    playerName(side).c_str());
        const std::string acc = decimal(ps.accuracy);
        // Zahl gross, darunter die Beschriftung (nebeneinander passt es mit der Monospace-Schrift nicht)
        dl->AddText(theme_.heading, 38 * s, ImVec2(x, accPos.y + 24 * s), Theme::u32(c.text), acc.c_str());
        dl->AddText(ImGui::GetFont(), 13.5f * s, ImVec2(x, accPos.y + 68 * s), Theme::u32(c.textMuted), tr("Genauigkeit"));
    }
    ImGui::Dummy(ImVec2(0, 92 * s));

    // --- Wer stand wie lange besser? ---------------------------------------------
    {
        const float w = ImGui::GetContentRegionAvail().x;
        const ImVec2 b0 = ImGui::GetCursorScreenPos();
        const float bh = 10 * s;
        const float ww = w * static_cast<float>(a.whiteBetter / 100.0);
        const float eq = w * static_cast<float>(a.balanced / 100.0);
        dl->AddRectFilled(b0, ImVec2(b0.x + w, b0.y + bh), Theme::u32(c.blackFill), 0.0f);
        dl->AddRectFilled(b0, ImVec2(b0.x + ww, b0.y + bh), Theme::u32(c.whiteFill), 0.0f);
        dl->AddRectFilled(ImVec2(b0.x + ww, b0.y), ImVec2(b0.x + ww + eq, b0.y + bh), Theme::u32(c.textMuted, 0.6f));
        dl->AddRect(b0, ImVec2(b0.x + w, b0.y + bh), Theme::u32(c.ink), 0.0f, 0, 1.3f * s);
        ImGui::Dummy(ImVec2(w, bh + 4 * s));
        // Drei Werte nebeneinander: Zahl gross, Bedeutung klein darunter
        const std::string vals[3] = {decimal(a.whiteBetter, 0) + " %", decimal(a.balanced, 0) + " %",
                                     decimal(a.blackBetter, 0) + " %"};
        const std::string labels[3] = {playerName(Color::White) + tr(" vorn"), tr("ausgeglichen"),
                                       playerName(Color::Black) + tr(" vorn")};
        const float y = ImGui::GetCursorScreenPos().y + 2 * s;
        ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
        ImFont* f = ImGui::GetFont();
        for (int k = 0; k < 3; ++k) {
            const float vw = hf->CalcTextSizeA(19 * s, FLT_MAX, 0.0f, vals[k].c_str()).x;
            const float lw = f->CalcTextSizeA(14 * s, FLT_MAX, 0.0f, labels[k].c_str()).x;
            // links, Mitte, rechts buendig
            const float colW = std::max(vw, lw);
            const float x = k == 0 ? b0.x : k == 1 ? b0.x + (w - colW) * 0.5f : b0.x + w - colW;
            const float ax = k == 0 ? 0.0f : k == 1 ? 0.5f : 1.0f;
            dl->AddText(hf, 19 * s, ImVec2(x + (colW - vw) * ax, y), Theme::u32(c.text), vals[k].c_str());
            dl->PushClipRect(ImVec2(b0.x, y), ImVec2(b0.x + w, y + 60 * s), true);
            dl->AddText(f, 14 * s, ImVec2(x + (colW - lw) * ax, y + 22 * s), Theme::u32(c.textMuted), labels[k].c_str());
            dl->PopClipRect();
        }
        ImGui::Dummy(ImVec2(w, 44 * s));
    }
    ImGui::Dummy(ImVec2(0, 4 * s));

    // Navigation zwischen Zuegen und Fehlern
    const int idx = viewPly() - 1;
    {
        auto findError = [&](int from, int dir) {
            for (int j = from + dir; j >= 0 && j < static_cast<int>(a.moves.size()); j += dir)
                if (isError(a.moves[static_cast<size_t>(j)].quality)) return j;
            return -1;
        };
        const int prevErr = findError(idx, -1), nextErr = findError(idx, +1);
        ImGui::Dummy(ImVec2(0, 4 * s));
        const float w = ImGui::GetContentRegionAvail().x;
        const float bh = 22.0f * s + 2 * ImGui::GetStyle().FramePadding.y;
        const ImVec2 n0 = ImGui::GetCursorScreenPos();
        dl->AddRectFilled(n0, ImVec2(n0.x + w, n0.y + bh), Theme::u32(c.surfaceRaised), 0.0f);
        const float w4 = w / 4;
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        if (iconButton("##aprevErr", icon::skipPrev, tr("Vorheriger Fehler"), false, w4, prevErr >= 0)) setView(prevErr + 1);
        ImGui::SameLine(0, 0);
        if (iconButton("##aprev", icon::prev, tr("Zug zurück (←)"), false, w4, viewPly() > 0)) setView(viewPly() - 1);
        ImGui::SameLine(0, 0);
        if (iconButton("##anext", icon::next, tr("Zug vor (→)"), false, w4, viewPly() < n)) setView(viewPly() + 1);
        ImGui::SameLine(0, 0);
        if (iconButton("##anextErr", icon::skipNext, tr("Nächster Fehler"), false, w4, nextErr >= 0)) setView(nextErr + 1);
        ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(0, 6 * s));

    // --- Zugkategorien je Spieler ------------------------------------------------
    if (ImGui::BeginTable("##cats", 3, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(tr("Kategorie"), ImGuiTableColumnFlags_WidthStretch, 3.0f);
        ImGui::TableSetupColumn("W", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("S", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        auto centered = [&](const char* text, ImVec4 col) {
            const float cw = ImGui::GetContentRegionAvail().x;
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (cw - ImGui::CalcTextSize(text).x) * 0.5f);
            ImGui::TextColored(col, "%s", text);
        };
        ImGui::TableNextRow();
        for (int col = 0; col < 2; ++col) {
            ImGui::TableSetColumnIndex(1 + col);
            const ImVec2 hp = ImGui::GetCursorScreenPos();
            const float cw = ImGui::GetContentRegionAvail().x;
            const ImVec2 disc(hp.x + cw * 0.5f, hp.y + ImGui::GetTextLineHeight() * 0.5f);
            dl->AddCircleFilled(disc, 7 * s, Theme::u32(col == 0 ? c.whiteFill : c.blackFill));
            dl->AddCircle(disc, 7 * s, Theme::u32(c.ink), 0, 1.3f * s);
            ImGui::Dummy(ImVec2(cw, ImGui::GetTextLineHeight()));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", playerName(col == 0 ? Color::White : Color::Black).c_str());
        }
        for (MoveQuality q : kOrder) {
            const int w = a.white.counts[static_cast<size_t>(q)];
            const int b = a.black.counts[static_cast<size_t>(q)];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            const ImVec2 rp = ImGui::GetCursorScreenPos();
            const float rad = 9 * s;
            theme_.qualityBadge(dl, q, ImVec2(rp.x + rad, rp.y + ImGui::GetTextLineHeight() * 0.5f), rad);
            ImGui::SetCursorScreenPos(ImVec2(rp.x + 2 * rad + 8 * s, rp.y));
            if (w + b == 0)
                ImGui::TextDisabled("%s", tr(qualityName(q)).c_str());
            else
                ImGui::TextUnformatted(tr(qualityName(q)).c_str());
            for (int col = 0; col < 2; ++col) {
                ImGui::TableSetColumnIndex(1 + col);
                const int v = col == 0 ? w : b;
                const std::string num = std::to_string(v);
                centered(num.c_str(), v == 0 ? alpha(c.textMuted, 0.5f) : theme_.quality(q));
            }
        }
        ImGui::EndTable();
    }

    ImGui::Dummy(ImVec2(0, 6 * s));
    sectionTitle(tr("Neu analysieren"));
    {
        const float btnW = ImGui::CalcTextSize(tr("Starten")).x + 52 * s;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - btnW - ImGui::GetStyle().ItemSpacing.x);
        ImGui::SliderInt("##depth2", &analysisDepth_, 4, 24, tr("Suchtiefe %d"));
        ImGui::SameLine();
        ImGui::BeginDisabled(engineBusy());
        if (ImGui::Button((std::string(icon::refresh) + tr("  Starten")).c_str(), ImVec2(-FLT_MIN, 0))) startAnalysis();
        ImGui::EndDisabled();
    }
    touchScroll();  // Handy: Wischen scrollt
    ImGui::EndChild();
}

}  // namespace chess::ui
