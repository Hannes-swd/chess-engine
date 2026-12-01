// Sammlungen: eine gute Partie mit Namen in eine Sammlung legen ("Meine besten Partien", "Taktik" ...).
//
// Keine eigene Datenbank: Name und Sammlung stehen als PGN-Tags [Title "..."] und [Collection "..."]
// in der Partiedatei selbst. So bleiben sie beim Kopieren, Exportieren und in anderen Programmen erhalten.

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "app/environment.hpp"
#include "ui/icons.hpp"

#include <algorithm>
#include <cstring>
#include <map>

namespace chess::ui {

namespace {

void copyTo(char* dst, size_t n, const std::string& src) {
    const size_t k = std::min(src.size(), n - 1);
    std::memcpy(dst, src.data(), k);
    dst[k] = 0;
}

std::string trimmed(const char* s) {
    std::string t = s;
    const size_t a = t.find_first_not_of(" \t");
    if (a == std::string::npos) return {};
    t = t.substr(a);
    t.erase(t.find_last_not_of(" \t") + 1);
    // Anfuehrungszeichen und Backslashes wuerden den PGN-Tag zerbrechen
    std::replace(t.begin(), t.end(), '"', '\'');
    std::replace(t.begin(), t.end(), '\\', '/');
    return t;
}

}  // namespace

bool GuiApp::canCollect() const {
    // Laufende Partien erst nach dem Ende – sonst jede Partie mit Zuegen (auch geoeffnete)
    return game_.ply() > 0 && !(bot_ && isLive() && !game_.outcome().over()) && !lanActive();
}

std::vector<std::pair<std::string, int>> GuiApp::collections() const {
    std::map<std::string, int> n;
    for (const SavedGame& g : savedGames_)
        if (!g.collection.empty()) ++n[g.collection];
    if (!gameCollection_.empty()) n.emplace(gameCollection_, 1);  // gerade gespeichert, Liste noch alt
    std::vector<std::pair<std::string, int>> out(n.begin(), n.end());
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second > b.second || (a.second == b.second && a.first < b.first); });
    return out;
}

void GuiApp::openCollectDialog() {
    if (!canCollect()) return;
    std::string title = gameTitle_;
    if (title.empty()) {
        std::string date = env::timestamp().substr(0, 10);  // 2026-11-30
        if (const auto it = std::find_if(loadedTags_.begin(), loadedTags_.end(), [](const auto& t) { return t.first == "Date"; });
            it != loadedTags_.end() && it->second.size() == 10 && it->second.find('?') == std::string::npos)
            date = it->second;
        const std::string shown = date.substr(8, 2) + "." + date.substr(5, 2) + "." + date.substr(0, 4);
        title = playerName(Color::White) + " – " + playerName(Color::Black) + ", " + shown;
    }
    copyTo(collectTitle_, sizeof(collectTitle_), title);
    std::string coll = gameCollection_;
    if (coll.empty()) {
        const auto all = collections();
        coll = all.empty() ? std::string(tr("Meine besten Partien")) : all.front().first;
    }
    copyTo(collectName_, sizeof(collectName_), coll);
    collectRequest_ = true;
}

void GuiApp::drawCollectDialog() {
    const char* id = "##collect";
    if (collectRequest_) {
        collectRequest_ = false;
        ImGui::OpenPopup(id);
    }
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float w = std::min(vp->WorkSize.x - 32 * s, 470 * s);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.42f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(w, 0));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, c.surface);
    ImGui::PushStyleColor(ImGuiCol_Border, c.ink);
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(c.bg.x, c.bg.y, c.bg.z, 0.6f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20 * s, 18 * s));
    const bool open = ImGui::BeginPopupModal(id, nullptr,
                                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);
    if (!open) return;

    const float innerW = w - 40 * s;
    ImGui::PushFont(theme_.heading, 22.0f);
    ImGui::TextColored(c.accent, "%s", static_cast<const char*>(icon::star));
    ImGui::SameLine(0, 10 * s);
    ImGui::TextUnformatted(tr("In Sammlung speichern"));
    ImGui::PopFont();
    ImGui::PushTextWrapPos(innerW);
    ImGui::TextColored(c.textMuted, "%s", tr("Gute Partien mit Namen ablegen – du findest sie unter Partien wieder."));
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0, 6 * s));

    ImGui::PushFont(theme_.strong, 0.0f);
    ImGui::TextUnformatted(tr("Name der Partie"));
    ImGui::PopFont();
    ImGui::SetNextItemWidth(innerW);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::InputText("##ctitle", collectTitle_, sizeof(collectTitle_));
    ImGui::Dummy(ImVec2(0, 4 * s));

    ImGui::PushFont(theme_.strong, 0.0f);
    ImGui::TextUnformatted(tr("Sammlung"));
    ImGui::PopFont();
    // Vorhandene Sammlungen als Chips (umbrechend), darunter freie Eingabe fuer eine neue
    {
        const auto all = collections();
        const float h = ImGui::GetFrameHeight() - 2 * s;
        const ImVec2 start = ImGui::GetCursorScreenPos();
        float x = start.x, y = start.y;
        int k = 0;
        for (const auto& [name, count] : all) {
            const std::string label = name + "  " + std::to_string(count);
            const float cw = chipWidth(label.c_str());
            if (x > start.x && x + cw > start.x + innerW) x = start.x, y += h + 6 * s;
            const std::string cid = "##cc" + std::to_string(k++);
            if (chip(cid.c_str(), label.c_str(), name == trimmed(collectName_), ImVec2(x, y), h))
                copyTo(collectName_, sizeof(collectName_), name);
            x += cw + 6 * s;
        }
        if (!all.empty()) ImGui::SetCursorScreenPos(ImVec2(start.x, y + h + 8 * s));
    }
    ImGui::SetNextItemWidth(innerW);
    ImGui::InputTextWithHint("##cname", tr("Neue Sammlung, z. B. Taktik-Highlights"), collectName_, sizeof(collectName_));
    ImGui::Dummy(ImVec2(0, 8 * s));

    const std::string name = trimmed(collectName_);
    const float half = (innerW - 8 * s) / 2;
    ImGui::PushFont(theme_.strong, 0.0f);
    ImGui::BeginDisabled(name.empty());
    if (primaryButton((std::string(icon::save) + "  " + tr("Speichern")).c_str(), ImVec2(half, 42 * s))) {
        gameTitle_ = trimmed(collectTitle_);
        gameCollection_ = name;
        savePgn(true);
        gamesScannedAt_ = -1000;  // Liste neu einlesen
        gamesCollection_.clear();
        setStatus(tr("Gespeichert in „") + name + "“");
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0, 8 * s);
    if (ImGui::Button(tr("Abbrechen"), ImVec2(half, 42 * s)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        ImGui::CloseCurrentPopup();
    ImGui::PopFont();
    if (!gameCollection_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Text, c.qBlunder);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
        if (ImGui::Button((std::string(icon::deleteOutline) + "  " + tr("Aus der Sammlung nehmen")).c_str())) {
            const std::string was = gameCollection_;
            gameCollection_.clear();
            gameTitle_.clear();
            savePgn(true);
            gamesScannedAt_ = -1000;
            setStatus(tr("Aus „") + was + tr("“ genommen – die Partie bleibt unter Partien"));
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
    }
    ImGui::EndPopup();
}

float GuiApp::collectionChips(float x0, float W, float y) {
    const auto all = collections();
    if (all.empty()) return y;
    const float s = theme_.scale;
    const float h = ImGui::GetFrameHeight() - 2 * s;
    float x = x0;
    auto one = [&](const std::string& label, bool sel, const std::string& value, int k) {
        const float cw = chipWidth(label.c_str());
        if (x > x0 && x + cw > x0 + W) x = x0, y += h + 6 * s;
        const std::string cid = "##gcol" + std::to_string(k);
        if (chip(cid.c_str(), label.c_str(), sel, ImVec2(x, y), h)) gamesCollection_ = value;
        x += cw + 6 * s;
    };
    one(std::string(icon::games) + "  " + tr("Alle Partien"), gamesCollection_.empty(), "", 0);
    int k = 1;
    for (const auto& [name, count] : all)
        one(std::string(icon::star) + "  " + name + "  " + std::to_string(count), gamesCollection_ == name, name, k++);
    return y + h + 12 * s;
}

}  // namespace chess::ui
