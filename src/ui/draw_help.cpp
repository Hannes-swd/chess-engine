// Warum Remis? – erklaert in Alltagssprache, wie es zum Remis kam, zeigt die Stelle auf dem Brett
// und gibt einen Tipp, wie man es naechstes Mal vermeidet. Dazu Warnungen waehrend der Partie,
// bevor eine Wiederholung oder die 50-Zuege-Regel zuschlaegt.

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "core/fen.hpp"
#include "core/notation.hpp"
#include "ui/icons.hpp"

#include <algorithm>
#include <cmath>

namespace chess::ui {

namespace {

// FEN ohne Zugzaehler: gleiche Stellung, gleiche Seite am Zug, gleiche Rochaderechte
std::string positionKey(const Position& p) {
    const std::string fen = toFen(p);
    size_t cut = 0;
    for (int i = 0; i < 4 && cut != std::string::npos; ++i) cut = fen.find(' ', cut + 1);
    return cut == std::string::npos ? fen : fen.substr(0, cut);
}

bool reasonIs(const std::string& reason, const char* key) { return reason == key || reason == tr(key); }

int material(const Position& p, Color c) {
    int sum = 0;
    for (Square s = 0; s < p.squareCount(); ++s) {
        const Piece& pc = p.at(s);
        if (pc.empty() || pc.color != c) continue;
        const PieceType& t = p.registry().get(pc.type);
        if (!t.royal) sum += t.value;
    }
    return sum;
}

std::string sideName(Color c) { return c == Color::White ? tr("Weiß") : tr("Schwarz"); }

// "23. Kg2" bzw. "23… Kg7" fuer die Ansicht nach `view` Halbzuegen
std::string endMoveLabel(const Game& g, int view) {
    if (view <= 0) return tr("Start");
    Position p = g.positionAt(view - 1);
    const int ply = view - 1;
    return std::to_string(ply / 2 + 1) + (ply % 2 ? "… " : ". ") + toSan(p, g.moves()[static_cast<size_t>(ply)]);
}

}  // namespace

GuiApp::DrawInfo GuiApp::drawInfo() const {
    DrawInfo d;
    const GameOutcome out = game_.outcome();
    if (out.result != GameResult::Draw) return d;
    const int n = game_.ply();
    const Position& cur = game_.position();
    // Aus wessen Sicht? Gegen einen Bot: deine. Sonst neutral.
    const bool vsBot = bot_ != nullptr;
    const Color you = vsBot ? opposite(botColor_) : Color::White;
    const int ahead = (material(cur, you) - material(cur, opposite(you))) / 100;  // Bauerneinheiten

    if (reasonIs(out.reason, "Patt")) {
        const Color stuck = cur.sideToMove();
        d.what = sideName(stuck) + tr(" ist nicht im Schach, hat aber keinen erlaubten Zug mehr. Das ist Patt – und Patt ist immer Remis, egal wie viel Material die andere Seite hat.");
        if (vsBot && stuck != you)
            d.tip = tr("Tipp: Wenn du gewinnst, lass dem gegnerischen König immer mindestens ein freies Feld – oder gib Schach, damit er ziehen muss.");
        d.showView = n;
    } else if (reasonIs(out.reason, "Dreifache Stellungswiederholung")) {
        const std::string key = positionKey(cur);
        std::vector<int> seen;
        for (int v = 0; v <= n; ++v)
            if (positionKey(game_.positionAt(v)) == key) seen.push_back(v);
        std::string list;
        for (size_t i = 0; i < seen.size(); ++i)
            list += (i ? (i + 1 == seen.size() ? tr(" und ") : ", ") : "") +
                    (seen[i] == 0 ? std::string(tr("zu Beginn")) : tr("nach ") + endMoveLabel(game_, seen[i]));
        d.what = tr("Dieselbe Stellung stand dreimal auf dem Brett: ") + list +
                 tr(". Dann ist die Partie automatisch Remis – meist, weil beide Seiten hin und her gezogen haben.");
        if (vsBot && ahead >= 2)
            d.tip = tr("Tipp: Du standst besser. Such einen anderen Zug, statt hin und her zu ziehen – eine Wiederholung schenkt das Remis her.");
        else if (vsBot && ahead <= -2)
            d.tip = tr("Gut gerettet: Mit weniger Material kann eine Wiederholung ein Remis sichern.");
        d.showView = seen.empty() ? -1 : seen.front();
    } else if (reasonIs(out.reason, "50-Züge-Regel")) {
        d.what = tr("50 Züge lang (je Seite) wurde keine Figur geschlagen und kein Bauer gezogen. Dann ist die Partie Remis.");
        if (vsBot && ahead >= 2)
            d.tip = tr("Tipp: Du hattest mehr Material. Ein Bauernzug oder ein Tausch setzt die Zählung zurück – und unter Üben → Endspiele lernst du die Mattführung.");
        d.showView = std::max(0, n - cur.halfmoveClock());
    } else if (reasonIs(out.reason, "Ungenügendes Material")) {
        d.what = tr("Es sind nur noch Könige und höchstens ein Läufer oder Springer übrig. Damit kann niemand mehr mattsetzen – deshalb Remis.");
        d.showView = n;
    } else if (reasonIs(out.reason, "Remis vereinbart")) {
        d.what = vsBot ? tr("Du hast Remis angeboten, und ") + bot_->profile().displayName(english()) + tr(" hat angenommen.")
                       : std::string(tr("Ihr habt euch auf Remis geeinigt."));
    } else if (reasonIs(out.reason, "Zeit abgelaufen, Gegner kann nicht mehr mattsetzen")) {
        d.what = tr("Die Zeit ist abgelaufen – aber die andere Seite hat nicht genug Material, um noch mattzusetzen. Deshalb Remis statt Niederlage.");
    } else {
        d.what = tr(out.reason);
    }
    return d;
}

void GuiApp::drawWarnings() {
    // Waehrend der Partie: vorher warnen, nicht erst hinterher erklaeren
    if (game_.outcome().over() || !isLive()) return;
    if (game_.repetitionCount() == 2) {
        setStatus(tr("Achtung: Diese Stellung gab es schon einmal. Noch einmal, und es ist Remis (Stellungswiederholung)."));
        return;
    }
    const int hm = game_.position().halfmoveClock();
    if (hm == 80 || hm == 90 || hm == 96)
        setStatus(tr("Noch ") + std::to_string((100 - hm) / 2) +
                  tr(" Züge ohne Schlagen oder Bauernzug, dann ist es Remis (50-Züge-Regel)."));
}

void GuiApp::gameEndBar() {
    // Analyse einer gerade beendeten Partie: Ergebnis, Warum, und der Weg zurueck (Revanche, neue Partie)
    const GameOutcome out = game_.outcome();
    if (!out.over() || game_.ply() == 0) return;
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const float W = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    ImFont* f = ImGui::GetFont();
    const float pad = 12 * s;

    std::string title = resultTitle(out);
    auto toResult = [&] {
        mode_ = Mode::Play;
        playTab_ = 1;
        view_ = -1;
        preview_.reset();
        resultDismissed_ = false;
    };
    auto again = [&] {
        if (bot_) {  // Revanche: gleicher Gegner, Farben getauscht
            selectedProfile_ = activeProfile_;
            if (colorChoice_ == 0) colorChoice_ = 1;
            else if (colorChoice_ == 1) colorChoice_ = 0;
            startNewGame();
            mode_ = Mode::Play;
            playTab_ = 1;
        } else {
            newGameChoice();
        }
    };
    if (narrow_) {
        // Handy: eine Zeile – Ergebnis links, "Ergebnis" und "Revanche" rechts (die Erklaerung steht in der Karte)
        const float rowH = ImGui::GetFrameHeight() + 12 * s;
        const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + W, a.y + rowH);
        theme_.box(dl, a, b, c.surfaceRaised, 1.5f);
        const std::string lAgain = std::string(bot_ ? icon::refresh : icon::add) + " " + (bot_ ? tr("Revanche") : tr("Neu"));
        const float fp = 2 * ImGui::GetStyle().FramePadding.x;
        const float wAgain = ImGui::CalcTextSize(lAgain.c_str()).x + fp, wBack = ImGui::CalcTextSize(icon::back).x + fp + 8 * s;
        const float bx = b.x - 6 * s - wAgain - 6 * s - wBack;
        dl->PushClipRect(a, ImVec2(bx - 6 * s, b.y), true);
        std::string head = title + (tr(out.reason).empty() ? "" : " · " + tr(out.reason));
        if (sf->CalcTextSizeA(14.5f * s, FLT_MAX, 0.0f, head.c_str()).x > bx - 16 * s - a.x) head = title;  // zu lang: nur "Verloren"
        dl->AddText(sf, 14.5f * s, ImVec2(a.x + 10 * s, a.y + (rowH - 14.5f * s) * 0.5f - 1 * s), Theme::u32(c.text), head.c_str());
        dl->PopClipRect();
        ImGui::SetCursorScreenPos(ImVec2(bx, a.y + 6 * s));
        if (ImGui::Button((std::string(icon::back) + "##res").c_str(), ImVec2(wBack, 0))) toResult();
        ImGui::SameLine(0, 6 * s);
        ImGui::PushFont(theme_.strong, 0.0f);
        if (primaryButton(lAgain.c_str(), ImVec2(wAgain, ImGui::GetFrameHeight()))) again();
        ImGui::PopFont();
        ImGui::SetCursorScreenPos(ImVec2(a.x, b.y + 8 * s));
        ImGui::Dummy(ImVec2(W, 0));
        return;
    }
    // Mit Warum und Stelle (Handy: siehe oben)
    const DrawInfo why = drawInfo();
    const std::string sub = tr(out.reason);
    const float wrapW = W - 2 * pad;
    const float whyH = why.what.empty() ? 0.0f : f->CalcTextSizeA(13.5f * s, FLT_MAX, wrapW, why.what.c_str()).y + 6 * s;
    const float tipH = why.tip.empty() ? 0.0f : f->CalcTextSizeA(13.5f * s, FLT_MAX, wrapW, why.tip.c_str()).y + 6 * s;
    const float btnH = 36 * s;
    const bool show = why.showView >= 0;
    const float linkH = show ? ImGui::GetFrameHeight() + 2 * s : 0.0f;
    const float h = pad + 22 * s + whyH + tipH + linkH + 8 * s + btnH + pad;
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + W, a.y + h);
    theme_.box(dl, a, b, c.surfaceRaised, 1.5f);
    float y = a.y + pad;
    const std::string head = title + (sub.empty() || sub == title ? "" : "  ·  " + sub);
    dl->PushClipRect(a, b, true);
    dl->AddText(sf, 15.5f * s, ImVec2(a.x + pad, y), Theme::u32(c.text), head.c_str());
    dl->PopClipRect();
    y += 22 * s;
    if (!why.what.empty()) {
        dl->AddText(f, 13.5f * s, ImVec2(a.x + pad, y), Theme::u32(c.textMuted), why.what.c_str(), nullptr, wrapW);
        y += whyH;
    }
    if (!why.tip.empty()) {
        dl->AddText(f, 13.5f * s, ImVec2(a.x + pad, y), Theme::u32(c.accent), why.tip.c_str(), nullptr, wrapW);
        y += tipH;
    }
    if (show) {
        ImGui::SetCursorScreenPos(ImVec2(a.x + pad - ImGui::GetStyle().FramePadding.x, y));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Text, c.accent);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
        if (ImGui::Button((std::string(icon::visibility) + "  " + tr("Stelle auf dem Brett zeigen")).c_str())) {
            preview_.reset();
            setView(why.showView);
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
        y += linkH;
    }
    y += 8 * s;
    // Knoepfe: Zum Ergebnis | Revanche (gegen Bots) bzw. Neue Partie | Stelle zeigen (bei Remis)
    ImGui::SetCursorScreenPos(ImVec2(a.x + pad, y));
    const bool rematch = bot_ != nullptr;
    const float bw = (W - 2 * pad - 6 * s) / 2;
    if (ImGui::Button((std::string(icon::back) + "  " + tr("Ergebnis")).c_str(), ImVec2(bw, btnH))) toResult();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Zurück zur Ergebnis-Karte mit Revanche, Nachspielen und neuer Partie"));
    ImGui::SameLine(0, 6 * s);
    ImGui::PushFont(theme_.strong, 0.0f);
    if (primaryButton((std::string(rematch ? icon::refresh : icon::add) + " " + (rematch ? tr("Revanche") : tr("Neue Partie"))).c_str(),
                      ImVec2(bw, btnH)))
        again();
    ImGui::PopFont();
    ImGui::SetCursorScreenPos(ImVec2(a.x, b.y + 10 * s));
    ImGui::Dummy(ImVec2(W, 0));
}

}  // namespace chess::ui
