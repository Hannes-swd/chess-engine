// Geheime Auswahl vor dem ersten Zug (Plugins mit rules.secret_pick, z. B. "Geheime Dame").
// Jede Seite waehlt verdeckt eigene Figuren aus, die sich danach in eine getarnte Figur verwandeln.
// Bots (und der WLAN-Gegner) waehlen zufaellig; zu zweit am Brett wird das Geraet dazwischen weitergegeben.

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "ui/gui_internal.hpp"
#include "ui/icons.hpp"

#include <algorithm>
#include <random>

namespace chess::ui {

std::optional<Color> GuiApp::secretViewer() const {
    if (lanActive()) return opposite(lanGame_.remote);
    if (bot_) return opposite(botColor_);
    if (!isLive() || game_.outcome().over()) return std::nullopt;  // zu zweit: nur waehrend der Partie
    return game_.position().sideToMove();  // wer am Zug ist, schaut gerade aufs Brett
}

void GuiApp::randomSecretPick(Color side, std::vector<Square>& out) {
    const auto& sp = game_.variant().secretPick;
    const Position& pos = game_.startPosition();
    const auto type = pos.registry().findById(sp.piece);
    if (!type) return;
    std::vector<Square> cand;
    for (Square s = 0; s < pos.squareCount(); ++s)
        if (pos.at(s).type == *type && pos.at(s).color == side) cand.push_back(s);
    std::shuffle(cand.begin(), cand.end(), std::mt19937{std::random_device{}()});
    for (int i = 0; i < sp.count && i < static_cast<int>(cand.size()); ++i) out.push_back(cand[static_cast<size_t>(i)]);
}

void GuiApp::beginSecretPick() {
    pick_ = SecretPickPhase{};
    if (!secretGame() || game_.ply() > 0) return;
    if (lanGame_.role == 2) return;  // WLAN-Gast: die Auswahl steuert der Gastgeber (lanApplyRemote)
    for (Color side : {Color::White, Color::Black}) {
        if (lanGame_.role == 1 && side == lanGame_.remote)
            pick_.remoteWaiting = true;  // der Gast waehlt auf seinem Geraet bzw. im Browser
        else if ((!bot_ || side != botColor_) && !secretAutoPick_)
            pick_.queue.push_back(side);
        else
            randomSecretPick(side, pick_.done);  // Bot waehlt zufaellig
    }
    pick_.active = true;
    playTab_ = 1;  // Brett und Erklaerung zeigen (Handy: nicht die Seite "Neue Partie")
    if (pick_.queue.empty() && !pick_.remoteWaiting) finishSecretPick();
}

bool GuiApp::lanReceivePick(const std::string& csv) {
    if (lanGame_.role != 1 || !pick_.active || !pick_.remoteWaiting) return false;
    const auto& sp = game_.variant().secretPick;
    const Position& pos = game_.startPosition();
    const auto type = pos.registry().findById(sp.piece);
    std::vector<Square> squares;
    size_t start = 0;
    while (start < csv.size()) {
        size_t comma = csv.find(',', start);
        if (comma == std::string::npos) comma = csv.size();
        const int sq = std::atoi(csv.substr(start, comma - start).c_str());
        if (sq < 0 || sq >= pos.squareCount() || !type || pos.at(sq).type != *type || pos.at(sq).color != lanGame_.remote ||
            std::find(squares.begin(), squares.end(), sq) != squares.end())
            return false;  // ungueltig: der Gast darf nochmal waehlen
        squares.push_back(sq);
        start = comma + 1;
    }
    if (static_cast<int>(squares.size()) != sp.count) return false;
    pick_.done.insert(pick_.done.end(), squares.begin(), squares.end());
    pick_.remoteWaiting = false;
    lanGame_.publishedAt = -100;
    if (pick_.queue.empty()) finishSecretPick();
    return true;
}

void GuiApp::finishSecretPick() {
    const auto& sp = game_.variant().secretPick;
    Position p = game_.startPosition();
    if (const auto becomes = p.registry().findById(sp.becomes))
        for (Square s : pick_.done) p.place(s, Piece{*becomes, p.at(s).color}, true);
    game_.replaceStart(p);
    pick_ = SecretPickPhase{};
    lastMoveTime_ = ImGui::GetTime();
    if (lanGame_.role == 1) {  // Gast bekommt die (getarnte) Stellung; neue gid = neu aufbauen
        lanGame_.gid += "s";
        lanGame_.publishedAt = -100;
    }
    setStatus(tr("Die geheime Auswahl steht – los geht's"));
}

bool GuiApp::secretPickBoardClick() {
    if (!pick_.active || pick_.handover || pick_.queue.empty() || pick_.sent) return false;
    if (!ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return false;
    const ImVec2 at = ImGui::GetIO().MouseClickedPos[0];
    const ImVec2 a = board_.boardMin(), b = board_.boardMax();
    if (at.x < a.x || at.y < a.y || at.x >= b.x || at.y >= b.y) return false;
    const Position& pos = game_.startPosition();
    const Square s = board_.squareAtScreen(pos, at);
    if (s == NoSquare) return false;
    const auto& sp = game_.variant().secretPick;
    const auto type = pos.registry().findById(sp.piece);
    const Color side = pick_.queue.front();
    if (!type || pos.at(s).type != *type || pos.at(s).color != side) return true;
    auto it = std::find(pick_.chosen.begin(), pick_.chosen.end(), s);
    if (it != pick_.chosen.end())
        pick_.chosen.erase(it);
    else if (static_cast<int>(pick_.chosen.size()) < sp.count)
        pick_.chosen.push_back(s);
    playSound(Sound::Kind::Move);
    return true;
}

void GuiApp::drawSecretMarks() {
    const Palette& c = theme_.p();
    const float cell = board_.cellSize();
    if (cell <= 0) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Position& pos = viewedPosition();
    if (pick_.active) {
        if (pick_.handover) return;
        // Auswahl des aktuellen Spielers: Kranz in Akzentfarbe
        for (Square s : pick_.chosen) {
            const ImVec2 m = board_.squareScreenMin(pos, s);
            dl->AddCircle(ImVec2(m.x + cell * 0.5f, m.y + cell * 0.5f), cell * 0.44f, Theme::u32(c.accent), 0,
                          cell * 0.07f);
        }
        return;
    }
    // Eigene getarnte Figuren: kleines Kroenchen-Zeichen in der Ecke (nur fuer den, der sie besitzt)
    const auto viewer = secretViewer();
    if (!viewer) return;
    for (Square s = 0; s < pos.squareCount(); ++s) {
        const Piece& p = pos.at(s);
        if (p.empty() || p.color != *viewer || pos.registry().get(p.type).looksLike.empty()) continue;
        const ImVec2 m = board_.squareScreenMin(pos, s);
        const ImVec2 ctr(m.x + cell * 0.80f, m.y + cell * 0.20f);
        dl->AddCircleFilled(ctr, cell * 0.13f, Theme::u32(c.accent));
        dl->AddCircle(ctr, cell * 0.13f, Theme::u32(c.ink), 0, cell * 0.025f);
        const float r = cell * 0.06f;  // Mini-Krone: drei Zacken
        dl->AddTriangleFilled(ImVec2(ctr.x - r * 1.2f, ctr.y + r * 0.6f), ImVec2(ctr.x + r * 1.2f, ctr.y + r * 0.6f),
                              ImVec2(ctr.x, ctr.y - r * 1.1f), Theme::u32(c.ink));
    }
}

void GuiApp::secretPickPanel() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const auto& sp = game_.variant().secretPick;
    ImGui::PushFont(theme_.strong, 16.0f);
    ImGui::TextColored(c.accent, "%s  %s", static_cast<const char*>(icon::visibilityOff), tr("Geheime Auswahl"));
    if (!pick_.handover && !pick_.queue.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(c.text, "  %d/%d", static_cast<int>(pick_.chosen.size()), sp.count);
    }
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0);
    if (pick_.handover) {
        const Color next = pick_.queue.front();
        ImGui::TextUnformatted(next == Color::White ? tr("Jetzt wählt Weiß. Schwarz bitte nicht hinschauen.")
                                                    : tr("Jetzt wählt Schwarz. Weiß bitte nicht hinschauen."));
        ImGui::PopTextWrapPos();
        if (primaryButton(next == Color::White ? tr("Weiß wählt jetzt") : tr("Schwarz wählt jetzt"), ImVec2(-FLT_MIN, 42 * s)))
            pick_.handover = false;
        ImGui::Separator();
        return;
    }
    if (pick_.queue.empty() || pick_.sent) {  // WLAN: auf den anderen warten
        ImGui::TextUnformatted((tr("Warte, bis ") + lanGame_.peerName + tr(" gewählt hat …")).c_str());
        ImGui::PopTextWrapPos();
        ImGui::Separator();
        return;
    }
    const Color side = pick_.queue.front();
    const bool hotseat = !bot_ && !lanActive();
    std::string who = hotseat ? (side == Color::White ? tr("Weiß: ") : tr("Schwarz: ")) : std::string();
    // Handy: wenig Platz unter dem Brett – kurzer Satz, die Knoepfe muessen sichtbar bleiben
    const std::string text = narrow_ || sp.text.empty() ? std::string(tr("Tippe deine geheimen Figuren auf dem Brett an."))
                                                        : sp.text;
    ImGui::TextUnformatted((who + text).c_str());
    ImGui::PopTextWrapPos();
    const float bw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (ImGui::Button(tr("Zufällig"), ImVec2(bw, 40 * s))) {
        pick_.chosen.clear();
        randomSecretPick(side, pick_.chosen);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(static_cast<int>(pick_.chosen.size()) < sp.count);
    if (primaryButton(tr("Fertig"), ImVec2(-FLT_MIN, 40 * s))) {
        if (lanGame_.role == 2) {  // WLAN-Gast: Auswahl an den Gastgeber schicken, der baut die Partie
            std::string csv;
            for (Square q : pick_.chosen) csv += (csv.empty() ? "" : ",") + std::to_string(q);
            lan_.sendAction("pick", csv);
            pick_.sent = true;
            ImGui::EndDisabled();
            ImGui::Separator();
            return;
        }
        pick_.done.insert(pick_.done.end(), pick_.chosen.begin(), pick_.chosen.end());
        if (pick_.queue.size() == 1 && pick_.remoteWaiting) {  // Gastgeber fertig, Gast waehlt noch
            pick_.chosen.clear();
            pick_.queue.clear();
            ImGui::EndDisabled();
            ImGui::Separator();
            return;
        }
        pick_.chosen.clear();
        pick_.queue.erase(pick_.queue.begin());
        if (pick_.queue.empty())
            finishSecretPick();
        else
            pick_.handover = true;  // zu zweit: erst weitergeben
    }
    ImGui::EndDisabled();
    ImGui::Separator();
}

}  // namespace chess::ui
