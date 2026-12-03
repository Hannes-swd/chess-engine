// Modpacks: mehrere Mods (und optional ein Texturpaket) als Gruppe, mit einem Tipp eingeschaltet.
//
// Ein Modpack ist ein Ordner im Plugins-Ordner mit einer Datei modpack.json:
//
//   {
//     "name": "Riesenschlacht", "name_en": "Giant battle",
//     "description": "...", "description_en": "...",
//     "mods": ["riesenbrett", "koenigshuegel"],     // Reihenfolge = Rangfolge (oben zuerst)
//     "texture": "holz"                             // optional: Texturpaket
//   }
//
// Eigene Modpacks entstehen auf der Mods-Seite aus der aktuellen Auswahl ("Als Modpack speichern").

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "app/environment.hpp"
#include "ui/icons.hpp"
#include "util/json.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace chess::ui {

namespace fs = std::filesystem;

namespace {

std::string jsonText(const std::string& s) {
    std::string out = "\"";
    for (char ch : s) {
        if (ch == '"' || ch == '\\') out += '\\';
        if (ch == '\n') {
            out += "\\n";
            continue;
        }
        out += ch;
    }
    return out + "\"";
}

// "Meine Mods!" -> "meine_mods"
std::string folderName(const std::string& name) {
    std::string out;
    for (unsigned char ch : name) {
        if (std::isalnum(ch)) out += static_cast<char>(std::tolower(ch));
        else if (!out.empty() && out.back() != '_') out += '_';
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out.empty() ? "modpack" : out;
}

}  // namespace

void GuiApp::reloadModpacks() {
    modpacks_.clear();
    std::vector<fs::path> roots{env::userPluginsDir()};
    if (sandbox_) roots.push_back(exeDir_ / "plugins");
    for (const fs::path& root : roots) {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(root, ec)) {
            const fs::path file = e.path() / "modpack.json";
            if (!e.is_directory() || !fs::exists(file)) continue;
            Modpack mp;
            mp.id = e.path().filename().string();
            if (std::any_of(modpacks_.begin(), modpacks_.end(), [&](const Modpack& m) { return m.id == mp.id; })) continue;
            mp.dir = e.path();
            mp.name = mp.id;
            std::ifstream in(file, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            std::string err;
            if (const auto v = json::parse(ss.str(), &err); v && v->isObject()) {
                mp.name = v->getString("name", mp.id);
                mp.nameEn = v->getString("name_en", "");
                mp.description = v->getString("description", "");
                mp.descriptionEn = v->getString("description_en", "");
                mp.texture = v->getString("texture", "");
                if (const json::Value* list = v->find("mods"); list && list->isArray())
                    for (const json::Value& m : list->asArray())
                        if (m.isString()) mp.mods.push_back(m.asString());
            } else {
                mp.error = "modpack.json: " + err;
            }
            modpacks_.push_back(std::move(mp));
        }
    }
    std::sort(modpacks_.begin(), modpacks_.end(), [](const Modpack& a, const Modpack& b) { return a.name < b.name; });
}

bool GuiApp::modpackActive(const Modpack& mp) const {
    std::vector<std::string> present;
    for (const std::string& id : mp.mods)
        if (std::any_of(plugins_.begin(), plugins_.end(), [&](const auto& p) { return p.id == id; })) present.push_back(id);
    if (present.empty() || settings_.plugins != present) return false;
    return mp.texture.empty() || settings_.texturePack == mp.texture;
}

void GuiApp::activateModpack(const Modpack& mp, bool startGame) {
    std::vector<std::string> present, missing;
    for (const std::string& id : mp.mods) {
        if (std::any_of(plugins_.begin(), plugins_.end(), [&](const auto& p) { return p.id == id; }))
            present.push_back(id);
        else
            missing.push_back(id);
    }
    settings_.plugins = present;
    if (!mp.texture.empty() &&
        std::any_of(texturePacks_.begin(), texturePacks_.end(), [&](const TexturePack& t) { return t.id == mp.texture; }))
        settings_.texturePack = mp.texture;
    applyTheme();
    saveSettings();
    const std::string name = english() && !mp.nameEn.empty() ? mp.nameEn : mp.name;
    if (!missing.empty()) {
        std::string m;
        for (const std::string& id : missing) m += (m.empty() ? "" : ", ") + id;
        setStatus(name + tr(": Mod fehlt – ") + m);
    } else {
        setStatus(name + tr(" ist an – gilt für Bots und Mehrspieler"));
    }
    if (startGame) {
        startNewGame();
        mode_ = Mode::Play;
        playTab_ = 1;
    }
}

float GuiApp::modpackSection(float x0, float W, float y) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    ImFont* f = ImGui::GetFont();

    dl->AddText(sf, 17 * s, ImVec2(x0, y), Theme::u32(c.text), tr("Modpacks"));
    y += 26 * s;
    dl->AddText(f, 13.5f * s, ImVec2(x0, y), Theme::u32(c.textMuted), tr("Mehrere Mods auf einmal: ein Tipp, und alle sind an."), nullptr, W);
    y += f->CalcTextSizeA(13.5f * s, FLT_MAX, W, tr("Mehrere Mods auf einmal: ein Tipp, und alle sind an.")).y + 10 * s;

    auto modName = [&](const std::string& id) {
        for (const auto& p : plugins_)
            if (p.id == id) return p.displayName(english());
        return id + tr(" (fehlt)");
    };
    std::string removeId;
    for (const Modpack& mp : modpacks_) {
        const bool active = modpackActive(mp);
        std::string line;
        for (const std::string& id : mp.mods) line += (line.empty() ? "" : " + ") + modName(id);
        if (!mp.texture.empty()) {
            std::string tex = mp.texture;
            for (const TexturePack& t : texturePacks_)
                if (t.id == mp.texture) tex = english() && !t.nameEn.empty() ? t.nameEn : t.name;
            line += (line.empty() ? "" : "; ") + std::string(tr("Texturen: ")) + tex;
        }
        if (!mp.error.empty()) line = mp.error;
        const std::string desc = english() && !mp.descriptionEn.empty() ? mp.descriptionEn : mp.description;
        // Text ueber die volle Breite, darunter eine Reihe Knoepfe
        const float textW = W - 28 * s;
        const float lineH = f->CalcTextSizeA(13.5f * s, FLT_MAX, textW, line.c_str()).y;
        const float descH = desc.empty() ? 0 : f->CalcTextSizeA(13 * s, FLT_MAX, textW, desc.c_str()).y + 4 * s;
        const float rowBtnH = 34 * s;
        const float h = 12 * s + 22 * s + lineH + descH + 10 * s + rowBtnH + 12 * s;
        const ImVec2 a(x0, y), b(x0 + W, y + h);
        theme_.box(dl, a, b, active ? ImVec4(c.highlight.x, c.highlight.y, c.highlight.z, 0.55f) : c.surface, active ? 2.0f : 1.0f);
        const std::string name = english() && !mp.nameEn.empty() ? mp.nameEn : mp.name;
        dl->AddText(sf, 16 * s, ImVec2(a.x + 14 * s, a.y + 12 * s), Theme::u32(c.text), name.c_str());
        if (active) {
            const float nw = sf->CalcTextSizeA(16 * s, FLT_MAX, 0.0f, name.c_str()).x;
            dl->AddText(f, 13 * s, ImVec2(a.x + 22 * s + nw, a.y + 14 * s), Theme::u32(c.qBest), tr("aktiv"));
        }
        dl->AddText(f, 13.5f * s, ImVec2(a.x + 14 * s, a.y + 36 * s), Theme::u32(mp.error.empty() ? c.text : c.qBlunder),
                    line.c_str(), nullptr, textW);
        if (!desc.empty())
            dl->AddText(f, 13 * s, ImVec2(a.x + 14 * s, a.y + 40 * s + lineH), Theme::u32(c.textMuted), desc.c_str(), nullptr, textW);
        // Knoepfe unten: Starten (Mods an + neue Partie) | Nur einschalten | Loeschen (zwei Klicks)
        ImGui::PushID(mp.id.c_str());
        const float by = b.y - 12 * s - rowBtnH;
        const bool confirming = modpackDeleteConfirm_ == mp.id;
        const float delW = confirming ? ImGui::CalcTextSize(tr("Wirklich?")).x + 24 * s : rowBtnH;
        const float spaceW = W - 28 * s - delW - 16 * s;  // fuer die zwei Hauptknoepfe
        // Platz nach Textlaenge aufteilen, damit kein Text abgeschnitten wird
        const std::string startLabel = std::string(icon::start) + "  " + tr("Starten");
        const float startNeed = ImGui::CalcTextSize(startLabel.c_str()).x + 24 * s;
        const float onNeed = ImGui::CalcTextSize(tr("Einschalten")).x + 24 * s;
        const float onW = active ? 0.0f : spaceW * onNeed / (startNeed + onNeed);
        const float startW = active ? spaceW : spaceW - onW;
        ImGui::BeginDisabled(!mp.error.empty());
        ImGui::SetCursorScreenPos(ImVec2(a.x + 14 * s, by));
        if (primaryButton(startLabel.c_str(), ImVec2(startW, rowBtnH))) activateModpack(mp, true);
        if (!active) {
            ImGui::SetCursorScreenPos(ImVec2(a.x + 14 * s + startW + 8 * s, by));
            if (ImGui::Button(tr("Einschalten"), ImVec2(onW - 8 * s, rowBtnH))) activateModpack(mp, false);
        }
        ImGui::EndDisabled();
        ImGui::SetCursorScreenPos(ImVec2(b.x - 14 * s - delW, by));
        ImGui::PushStyleColor(ImGuiCol_Text, confirming ? ImVec4(1, 1, 1, 1) : c.qBlunder);
        ImGui::PushStyleColor(ImGuiCol_Button, confirming ? c.qBlunder : c.surface);
        if (ImGui::Button(confirming ? tr("Wirklich?") : static_cast<const char*>(icon::deleteOutline), ImVec2(delW, rowBtnH))) {
            if (confirming) removeId = mp.id;
            else modpackDeleteConfirm_ = mp.id;
        }
        ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered() && !confirming) ImGui::SetTooltip("%s", tr("Modpack löschen"));
        ImGui::PopID();
        y += h + 8 * s;
    }
    if (modpacks_.empty()) {
        dl->AddText(f, 13.5f * s, ImVec2(x0, y), Theme::u32(c.textMuted), tr("Noch keine Modpacks."));
        y += 24 * s;
    }
    if (!removeId.empty()) {
        modpackDeleteConfirm_.clear();
        for (const Modpack& mp : modpacks_)
            if (mp.id == removeId && !sandbox_) {
                std::error_code ec;
                fs::remove_all(mp.dir, ec);
            }
        reloadModpacks();
        setStatus(tr("Modpack gelöscht"));
    }

    // Aktuelle Auswahl als eigenes Modpack speichern
    y += 4 * s;
    ImGui::SetCursorScreenPos(ImVec2(x0, y));
    const float saveW = std::min(ImGui::CalcTextSize(tr("Auswahl speichern")).x + 2 * ImGui::GetStyle().FramePadding.x + 8 * s, W * 0.5f);
    ImGui::SetNextItemWidth(W - saveW - 8 * s);
    ImGui::InputTextWithHint("##mpname", tr("Modpack-Name"), modpackNameBuf_, sizeof(modpackNameBuf_));  // kurz: passt auch am Handy
    ImGui::SameLine(0, 8 * s);
    ImGui::BeginDisabled(settings_.plugins.empty() || !modpackNameBuf_[0]);
    if (ImGui::Button(tr("Auswahl speichern"), ImVec2(saveW, 0))) {
        const std::string name = modpackNameBuf_;
        std::string base = folderName(name), id = base;
        for (int n = 2; fs::exists(env::userPluginsDir() / id); ++n) id = base + "_" + std::to_string(n);
        std::string text = "{\n  \"name\": " + jsonText(name) + ",\n  \"mods\": [";
        for (size_t i = 0; i < settings_.plugins.size(); ++i) text += (i ? ", " : "") + jsonText(settings_.plugins[i]);
        text += "]";
        if (!settings_.texturePack.empty()) text += ",\n  \"texture\": " + jsonText(settings_.texturePack);
        text += "\n}\n";
        if (!sandbox_) {
            std::error_code ec;
            fs::create_directories(env::userPluginsDir() / id, ec);
            std::ofstream(env::userPluginsDir() / id / "modpack.json", std::ios::binary) << text;
        }
        modpackNameBuf_[0] = 0;
        reloadModpacks();
        setStatus(tr("Modpack gespeichert: ") + name);
    }
    ImGui::EndDisabled();
    y = ImGui::GetItemRectMax().y + 4 * s;
    if (settings_.plugins.empty()) {
        dl->AddText(f, 12.5f * s, ImVec2(x0, y), Theme::u32(c.textMuted), tr("Erst Mods einschalten, dann als Modpack speichern."), nullptr, W);
        y += 20 * s;
    }
    return y + 10 * s;
}

}  // namespace chess::ui
