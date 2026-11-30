// Texturpakete: eigene Figurenbilder und Bretter, ohne die Regeln zu aendern.
//
// Ein Texturpaket ist ein Ordner im Plugins-Ordner (Dokumente\ChessEngine\Plugins) mit einer Datei
// textures.json, z. B.:
//
//   {
//     "name": "Holz", "name_en": "Wood", "author": "...",
//     "pieces": {
//       "white": { "king": "figuren/weiss_koenig.png", "queen": "...", ... },
//       "black": { "king": "figuren/schwarz_koenig.png", ... }
//     },
//     "board": { "light": "#E9D3AE", "dark": "#A0703F", "image": "brett.png" }
//   }
//
// Alles ist optional: nur Brettfarben, nur ein paar Figuren ... Fehlende Figuren zeichnet der
// gewaehlte Figurensatz. Weil nur das Aussehen wechselt, gilt ein Paket ueberall – auch in Aufgaben.

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "app/environment.hpp"
#include "ui/icons.hpp"
#include "util/json.hpp"

#include <SDL.h>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace chess::ui {

namespace fs = std::filesystem;

namespace {

std::optional<ImVec4> parseColor(const std::string& text) {
    std::string h = text;
    if (!h.empty() && h[0] == '#') h.erase(0, 1);
    if (h.size() != 6 || h.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return std::nullopt;
    const unsigned v = static_cast<unsigned>(std::strtoul(h.c_str(), nullptr, 16));
    return ImVec4(((v >> 16) & 255) / 255.0f, ((v >> 8) & 255) / 255.0f, (v & 255) / 255.0f, 1.0f);
}

// Nur Dateien innerhalb des Paket-Ordners (kein absoluter Pfad, kein "..")
std::string insidePath(const fs::path& dir, const std::string& rel) {
    if (rel.empty()) return {};
    const fs::path r = fs::path(rel).lexically_normal();
    if (r.is_absolute() || r.has_root_name() || (!r.empty() && *r.begin() == "..")) return {};
    return (dir / r).string();
}

}  // namespace

void GuiApp::reloadTexturePacks() {
    texturePacks_.clear();
    std::vector<fs::path> roots{env::userPluginsDir()};
    if (sandbox_) roots.push_back(exeDir_ / "plugins");  // Testmodus: Beispiele direkt aus dem Programmordner
    for (const fs::path& root : roots) {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(root, ec)) {
            const fs::path file = e.path() / "textures.json";
            if (!e.is_directory() || !fs::exists(file)) continue;
            TexturePack pack;
            pack.id = e.path().filename().string();
            if (std::any_of(texturePacks_.begin(), texturePacks_.end(), [&](const TexturePack& p) { return p.id == pack.id; }))
                continue;  // eigener Ordner hat Vorrang vor dem Beispiel
            pack.dir = e.path();
            pack.name = pack.id;
            std::ifstream in(file, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            std::string err;
            const auto v = json::parse(ss.str(), &err);
            if (!v || !v->isObject()) {
                pack.error = "textures.json: " + err;
                texturePacks_.push_back(std::move(pack));
                continue;
            }
            pack.name = v->getString("name", pack.id);
            pack.nameEn = v->getString("name_en", "");
            pack.author = v->getString("author", "");
            if (const json::Value* pieces = v->find("pieces"); pieces && pieces->isObject()) {
                for (const auto& [side, target] : {std::pair<const char*, std::map<std::string, std::string>*>{"white", &pack.white},
                                                   {"black", &pack.black}}) {
                    if (const json::Value* m = pieces->find(side); m && m->isObject())
                        for (const auto& [id, val] : m->asObject())
                            if (val.isString())
                                if (std::string p = insidePath(pack.dir, val.asString()); !p.empty()) (*target)[id] = p;
                }
            }
            if (const json::Value* board = v->find("board"); board && board->isObject()) {
                pack.light = parseColor(board->getString("light", ""));
                pack.dark = parseColor(board->getString("dark", ""));
                pack.board = insidePath(pack.dir, board->getString("image", ""));
            }
            texturePacks_.push_back(std::move(pack));
        }
    }
    std::sort(texturePacks_.begin(), texturePacks_.end(),
              [](const TexturePack& a, const TexturePack& b) { return a.name < b.name; });
}

void GuiApp::applyTexturePack() {
    theme_.packWhite.clear();
    theme_.packBlack.clear();
    theme_.packBoard.clear();
    theme_.setBoard(settings_.boardTheme);
    const auto it = std::find_if(texturePacks_.begin(), texturePacks_.end(),
                                 [&](const TexturePack& p) { return p.id == settings_.texturePack; });
    if (it == texturePacks_.end() || !it->error.empty()) return;
    theme_.packWhite = it->white;
    theme_.packBlack = it->black;
    theme_.packBoard = it->board;
    if (it->light && it->dark) theme_.setBoardColors(*it->light, *it->dark);
}

bool GuiApp::texturePackPicker() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    bool changed = false;
    // Karten: "Keins" + jedes Paket, mit kleiner Vorschau (Koenig und Springer auf den Brettfarben)
    const float gapX = 6 * s;
    const int perRow = 3;
    const float tw = (ImGui::GetContentRegionAvail().x - (perRow - 1) * gapX) / perRow;
    const float th = 74 * s;
    PieceType king, knight;
    king.id = "king", king.symbol = 'K', king.royal = true;
    knight.id = "knight", knight.symbol = 'N';
    const int n = static_cast<int>(texturePacks_.size()) + 1;
    for (int i = 0; i < n; ++i) {
        const TexturePack* pack = i == 0 ? nullptr : &texturePacks_[static_cast<size_t>(i - 1)];
        const std::string id = pack ? pack->id : std::string();
        if (i % perRow) ImGui::SameLine(0, gapX);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImGui::PushID(500 + i);
        if (ImGui::InvisibleButton("##pack", ImVec2(tw, th)) && (!pack || pack->error.empty())) {
            settings_.texturePack = id;
            applyTheme();
            changed = true;
        }
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        if (hovered && pack && !pack->error.empty()) ImGui::SetTooltip("%s", pack->error.c_str());
        else if (hovered && pack && !pack->author.empty()) ImGui::SetTooltip("%s %s", tr("von"), pack->author.c_str());
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const bool sel = settings_.texturePack == id;
        // Vorschau: zwei Felder in den Brettfarben des Pakets, darauf Koenig und Springer
        const ImVec4 light = pack && pack->light ? *pack->light : Theme::boardThemes()[static_cast<size_t>(std::clamp(settings_.boardTheme, 0, static_cast<int>(Theme::boardThemes().size()) - 1))].light;
        const ImVec4 dark = pack && pack->dark ? *pack->dark : Theme::boardThemes()[static_cast<size_t>(std::clamp(settings_.boardTheme, 0, static_cast<int>(Theme::boardThemes().size()) - 1))].dark;
        const float cell = 34 * s;
        const ImVec2 b0(p0.x + tw * 0.5f - cell, p0.y + 6 * s);
        dl->AddRectFilled(b0, ImVec2(b0.x + cell, b0.y + cell), Theme::u32(light));
        dl->AddRectFilled(ImVec2(b0.x + cell, b0.y), ImVec2(b0.x + 2 * cell, b0.y + cell), Theme::u32(dark));
        const auto keepW = theme_.packWhite, keepB = theme_.packBlack;
        theme_.packWhite = pack ? pack->white : std::map<std::string, std::string>{};
        theme_.packBlack = pack ? pack->black : std::map<std::string, std::string>{};
        BoardView::drawPiece(dl, theme_, king, Color::White, ImVec2(b0.x + cell * 0.5f, b0.y + cell * 0.5f), cell);
        BoardView::drawPiece(dl, theme_, knight, Color::Black, ImVec2(b0.x + cell * 1.5f, b0.y + cell * 0.5f), cell);
        theme_.packWhite = keepW;
        theme_.packBlack = keepB;
        if (sel || hovered)
            dl->AddRect(p0, ImVec2(p0.x + tw, p0.y + th), Theme::u32(sel ? c.ink : c.border), 0.0f, 0, sel ? 2.0f * s : 1.0f * s);
        const std::string name = pack ? (english() && !pack->nameEn.empty() ? pack->nameEn : pack->name) : std::string(tr("Keins"));
        const ImVec2 ns = ImGui::GetFont()->CalcTextSizeA(14 * s, FLT_MAX, 0.0f, name.c_str());
        dl->PushClipRect(p0, ImVec2(p0.x + tw, p0.y + th), true);
        dl->AddText(ImGui::GetFont(), 14 * s, ImVec2(p0.x + std::max(4 * s, (tw - ns.x) * 0.5f), p0.y + th - 22 * s),
                    Theme::u32(pack && !pack->error.empty() ? c.qBlunder : c.text, sel ? 1.0f : 0.85f), name.c_str());
        dl->PopClipRect();
    }
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(c.textMuted, "%s",
                       tr("Eigenes Paket: Ordner mit textures.json in den Plugins-Ordner legen (Anleitung: Texturpakete in PLUGINS.md)."));
    ImGui::PopTextWrapPos();
#ifndef __ANDROID__
    if (ImGui::Button((std::string(icon::folder) + "  " + tr("Plugins-Ordner öffnen")).c_str(), ImVec2(-FLT_MIN, 0))) {
        const fs::path dir = env::userPluginsDir();
        SDL_OpenURL(("file:///" + dir.generic_string()).c_str());
    }
#endif
    if (ImGui::Button((std::string(icon::refresh) + "  " + tr("Neu einlesen")).c_str(), ImVec2(-FLT_MIN, 0))) {
        reloadTexturePacks();
        applyTheme();
    }
    return changed;
}

}  // namespace chess::ui
