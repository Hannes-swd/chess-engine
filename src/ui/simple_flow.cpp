// Gemeinsame Bausteine fuer den einfachen Ablauf: Bedenkzeit, Farbe und aktive Mods in einer Zeile
// (Seiten "Gegen Bots" und "Mehrspieler").

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "ui/gui_internal.hpp"
#include "ui/icons.hpp"

#include <algorithm>

namespace chess::ui {

float GuiApp::gameOptionsRow(float x0, float W, float y, int& tc, int& color) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* f = ImGui::GetFont();
    const float chipH = 36 * s, gapX = 8 * s;
    float x = x0;
    const float maxX = x0 + W;
    auto label = [&](const char* t) {
        const float tw = f->CalcTextSizeA(14 * s, FLT_MAX, 0.0f, t).x;
        if (x + tw + 60 * s > maxX && x > x0) {  // Beschriftung nie allein am Zeilenende
            x = x0;
            y += chipH + gapX;
        }
        dl->AddText(f, 14 * s, ImVec2(x, y + (chipH - 14 * s) * 0.5f), Theme::u32(c.textMuted), t);
        x += tw + 10 * s;
    };
    auto put = [&](const char* id, const char* text, bool selected) {
        const float w = chipWidth(text);
        if (x + w > maxX && x > x0) {
            x = x0;
            y += chipH + gapX;
        }
        const bool hit = chip(id, text, selected, ImVec2(x, y), chipH);
        x += w + gapX;
        return hit;
    };
    label(tr("Bedenkzeit"));
    for (int i = 0; i < detail::kTimePresetCount; ++i) {
        if (detail::kTimePresets[i].minutes < 0) continue;  // "Eigene" gibt es unter Partie > Neue Partie
        const std::string id = "##tc" + std::to_string(i);
        if (put(id.c_str(), tr(detail::kTimePresets[i].label), tc == i)) tc = i;
    }
    x += 12 * s;
    const char* colors[] = {tr("Weiß"), tr("Schwarz"), tr("Zufall")};
    {  // "Du spielst" und die drei Farben bleiben zusammen in einer Zeile
        float need = f->CalcTextSizeA(14 * s, FLT_MAX, 0.0f, tr("Du spielst")).x + 10 * s;
        for (const char* col : colors) need += chipWidth(col) + gapX;
        if (x + need > maxX && x > x0) {
            x = x0;
            y += chipH + gapX;
        }
    }
    label(tr("Du spielst"));
    for (int i = 0; i < 3; ++i) {
        const std::string id = "##col" + std::to_string(i);
        if (put(id.c_str(), colors[i], color == i)) color = i;
    }
    y += chipH + 10 * s;

    // Aktive Mods gelten fuer diese Partien – mit Link zum Aendern
    std::string mods;
    for (const std::string& id : settings_.plugins) {
        std::string name = id;
        for (const plugins::PluginInfo& pi : plugins_)
            if (pi.id == id) name = english() && !pi.nameEn.empty() ? pi.nameEn : pi.name;
        mods += (mods.empty() ? "" : ", ") + name;
    }
    const std::string text = mods.empty() ? std::string(tr("Normales Schach – keine Mods aktiv.")) : tr("Aktive Mods: ") + mods;
    ImGui::SetCursorScreenPos(ImVec2(x0, y));
    const float linkW = ImGui::CalcTextSize(tr("Mods ändern")).x + 16 * s;
    const bool fits = ImGui::CalcTextSize(text.c_str()).x + linkW + 12 * s < W;
    ImGui::PushTextWrapPos(x0 + W);
    ImGui::TextColored(c.textMuted, "%s", text.c_str());
    ImGui::PopTextWrapPos();
    if (fits)
        ImGui::SameLine();
    else
        ImGui::SetCursorScreenPos(ImVec2(x0, ImGui::GetCursorScreenPos().y));  // naechste Zeile, buendig mit dem Text
    ImGui::PushStyleColor(ImGuiCol_Text, c.accent);
    if (ImGui::SmallButton(tr("Mods ändern"))) mode_ = Mode::Plugins;
    ImGui::PopStyleColor();
    return ImGui::GetItemRectMax().y + 4 * s;
}

// Kasten "Spielen" auf der Startseite: genau drei Wege, untereinander, so hoch wie der Platz erlaubt.
// Der erste (Gegen Bots) ist orange wie frueher "Partie starten".
void GuiApp::homePlayButtons(float x, float y, float w, float h, float fontSize) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    struct Entry {
        const Icon* glyph;
        const char* label;
        Mode mode;
    };
    const Entry entries[3] = {{&icon::bot, tr("Gegen Bots"), Mode::Bots},
                              {&icon::people, tr("Mehrspieler"), Mode::Lan},
                              {&icon::bolt, tr("Üben"), Mode::Practice}};
    const float gapY = 8 * s;
    const float eh = std::max(40 * s, (h - 2 * gapY) / 3);
    for (int i = 0; i < 3; ++i) {
        const ImVec2 a(x, y + i * (eh + gapY)), b(x + w, a.y + eh);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        const bool clicked = ImGui::InvisibleButton("##home3", ImVec2(w, eh));
        const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemActive();
        ImGui::PopID();
        const bool primary = i == 0;
        theme_.box(dl, a, b, primary ? (hovered ? c.highlight : c.accent) : (hovered ? c.surfaceRaised : c.surface),
                   primary ? 1.5f : 1.0f);
        const ImU32 col = Theme::u32(primary ? (hovered ? c.highlightText : c.accentText) : c.text);
        const float fs = fontSize * s;
        const ImVec2 ls = sf->CalcTextSizeA(fs, FLT_MAX, 0.0f, entries[i].label);
        const float lx = a.x + (w - ls.x) * 0.5f + 14 * s;
        Theme::glyphCentered(dl, theme_.body, fs * 1.35f, ImVec2(lx - 20 * s, a.y + eh * 0.5f), col, *entries[i].glyph);
        dl->AddText(sf, fs, ImVec2(lx, a.y + (eh - ls.y) * 0.5f), col, entries[i].label);
        if (clicked) {
            if (entries[i].mode == Mode::Practice) {
                practice_.kind = PracticeKind::None;
                drill_.reset();
                practiceCat_ = -1;
            }
            if (entries[i].mode == Mode::Lan) lanView_ = 0;
            mode_ = entries[i].mode;
        }
    }
}

}  // namespace chess::ui
