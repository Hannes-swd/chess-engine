// Ganze Seiten ohne Brett: Bots, Training (Uebersicht), Einstellungen, dazu die gemeinsamen Bausteine
// (gelbes Kopfband, Filter-Chips, Kennzahl-Kacheln). Statistik und Partien stehen in eigenen Dateien.
// Das Brett erscheint nur dort, wo gespielt, analysiert oder geuebt wird.

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "core/fen.hpp"
#include "core/notation.hpp"
#include "core/openings.hpp"
#include "ui/icons.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <map>

namespace chess::ui {

namespace {

ImVec4 alpha(ImVec4 c, float a) {
    c.w = a;
    return c;
}

std::string lowerAscii(std::string s) {
    for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

// "1,5–9 s" bzw. "1.5–9 s"
std::string seconds(int ms) {
    char buf[32];
    if (ms % 1000 == 0)
        std::snprintf(buf, sizeof(buf), "%d", ms / 1000);
    else
        std::snprintf(buf, sizeof(buf), "%.1f", ms / 1000.0);
    std::string s = buf;
    if (!english()) std::replace(s.begin(), s.end(), '.', ',');
    return s;
}

}  // namespace

// ===========================================================================
// Bausteine
// ===========================================================================

bool GuiApp::isPageMode() const {
    if (zen_) return false;
    switch (mode_) {
        case Mode::Home:
        case Mode::Bots:
        case Mode::Games:
        case Mode::Stats:
        case Mode::Settings:
        case Mode::Lan: return true;
        case Mode::Training: return !drill_.has_value();  // waehrend einer Aufgabe: Brett
        case Mode::Plugins: return narrow_;               // Handy: eigene Seite statt Detail + Spalten
        case Mode::Practice:  // Uebersicht und Schachuhr als ganze Seite, sonst Brett
            return practice_.kind == PracticeKind::None || practice_.kind == PracticeKind::Clock;
        default: return false;
    }
}

GuiApp::PageFrame GuiApp::pageHeader(const char* title, const std::string& subtitle, float maxWidth) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();
    const float ww = ImGui::GetWindowWidth() - (ImGui::GetScrollMaxY() > 0 ? ImGui::GetStyle().ScrollbarSize : 0.0f);
    const float top = ImGui::GetCursorScreenPos().y;

    PageFrame f;
    const float margin = narrow_ ? 12 * s : 36 * s;
    f.W = std::min(ww - 2 * margin, maxWidth * s);
    f.x0 = wp.x + (ww - f.W) * 0.5f;

    // Kopfband ueber die ganze Breite, Text in der Inhaltsspalte (Handy: kleiner, Untertitel bricht um)
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    const float titleSize = narrow_ ? 28 * s : 36 * s, subSize = narrow_ ? 14 * s : 16 * s;
    const float subH = ImGui::GetFont()->CalcTextSizeA(subSize, FLT_MAX, f.W, subtitle.c_str()).y;
    const float bandH = narrow_ ? 22 * s + titleSize + 10 * s + subH + 20 * s : 124 * s;
    dl->AddRectFilled(ImVec2(wp.x, top), ImVec2(wp.x + ww, top + bandH), Theme::u32(c.highlight));
    dl->AddLine(ImVec2(wp.x, top + bandH), ImVec2(wp.x + ww, top + bandH), Theme::u32(c.ink), 1.5f * s);
    dl->AddText(hf, titleSize, ImVec2(f.x0, top + (narrow_ ? 18 * s : 26 * s)), Theme::u32(c.highlightText), title);
    dl->AddText(ImGui::GetFont(), subSize, ImVec2(f.x0, top + (narrow_ ? 22 * s + titleSize + 6 * s : 76 * s)),
                Theme::u32(c.highlightText, 0.78f), subtitle.c_str(), nullptr, narrow_ ? f.W : 0.0f);
    f.y = top + bandH + (narrow_ ? 14 * s : 26 * s);
    bandH_ = bandH;
    return f;
}

void GuiApp::pageEnd(const PageFrame& f) {
    ImGui::SetCursorScreenPos(ImVec2(f.x0, f.y));
    ImGui::Dummy(ImVec2(f.W, 30 * theme_.scale));
}

float GuiApp::chipWidth(const char* label) const {
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    return sf->CalcTextSizeA(15 * theme_.scale, FLT_MAX, 0.0f, label).x + 28 * theme_.scale;
}

bool GuiApp::chip(const char* id, const char* label, bool selected, ImVec2 at, float height) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const float w = chipWidth(label);
    const float h = height;  // in Pixeln (Aufrufer skalieren)
    ImGui::SetCursorScreenPos(at);
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 b(at.x + w, at.y + h);
    theme_.box(dl, at, b, selected ? c.accent : hovered ? c.surfaceRaised : c.surface, selected ? 1.5f : 1.0f);
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    const ImVec2 ts = sf->CalcTextSizeA(15 * s, FLT_MAX, 0.0f, label);
    dl->AddText(sf, 15 * s, ImVec2(at.x + (w - ts.x) * 0.5f, at.y + (h - ts.y) * 0.5f),
                Theme::u32(selected ? c.accentText : c.text), label);
    return clicked;
}

void GuiApp::statTile(ImDrawList* dl, ImVec2 a, ImVec2 b, const std::string& value, const char* label,
                      const ImVec4& valueCol) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    theme_.box(dl, a, b);
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    dl->AddText(hf, 32 * s, ImVec2(a.x + 16 * s, a.y + 12 * s), Theme::u32(valueCol), value.c_str());
    dl->PushClipRect(a, b, true);
    // Beschriftung bricht um, wenn die Kachel schmal ist (Handy)
    const float wrapW = b.x - a.x - 24 * s;
    const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(13.5f * s, FLT_MAX, wrapW, label);
    dl->AddText(ImGui::GetFont(), 13.5f * s, ImVec2(a.x + 16 * s, std::min(b.y - 28 * s, b.y - 12 * s - ts.y)),
                Theme::u32(c.textMuted), label, nullptr, wrapW);
    dl->PopClipRect();
}

// ===========================================================================
// Bots: Staerkeleiter, Karten mit Stil-Werten, rechts der Editor
// ===========================================================================

void GuiApp::pageBots() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    if (ImGui::GetTime() - gamesScannedAt_ > 4.0) scanSavedGames();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    ImFont* f = ImGui::GetFont();
    const bool sf_on = stockfish_ != nullptr;

    PageFrame pf = pageHeader(tr("Gegen Bots"), tr("Tippe einen Gegner an – die Partie startet sofort. Mit dem Zahnrad passt du ihn an."));
    const float gap = 16 * s, pad = 16 * s;
    // Handy: alles untereinander (Leiter, Karten, Editor), sonst Editor rechts daneben
    const bool editing = botEditOpen_ && selectedProfile_ >= 0 && selectedProfile_ < static_cast<int>(profiles_.size());
    const float sideW = narrow_ ? pf.W : std::clamp(pf.W * 0.32f, 340 * s, 420 * s);
    const float mainW = narrow_ || !editing ? pf.W : pf.W - sideW - gap;
    float y = pf.y;
    // Ein Tipp auf einen Bot startet die Partie – mit der Bedenkzeit und Farbe von hier oben
    auto startAgainst = [&](int index) {
        selectedProfile_ = index;
        botEditOpen_ = false;
        startNewGame();
        mode_ = Mode::Play;
        playTab_ = 1;
    };
    y = gameOptionsRow(pf.x0, mainW, y, tcPreset_, colorChoice_) + gap;

    // Bilanz gegen jeden Bot (gespeicherte Partien, Name wie in der Datei)
    struct Rec {
        int w = 0, d = 0, l = 0;
    };
    std::map<std::string, Rec> rec;
    for (const SavedGame& g : savedGames_) {
        const bool w = g.white == "Du", b = g.black == "Du";
        if (!w && !b) continue;
        Rec& r = rec[w ? g.black : g.white];
        if (g.result == "1/2-1/2") ++r.d;
        else if ((w && g.result == "1-0") || (b && g.result == "0-1")) ++r.w;
        else if (g.result == "1-0" || g.result == "0-1") ++r.l;
    }

    // --- Staerkeleiter: alle Bots und du auf einer Elo-Achse ------------------------------------
    if (!(narrow_ && editing)) {  // Handy beim Anpassen: nur der Editor
        const float h = (narrow_ ? 200 : 176) * s;
        theme_.box(dl, ImVec2(pf.x0, y), ImVec2(pf.x0 + mainW, y + h));
        dl->AddText(sf, 16 * s, ImVec2(pf.x0 + pad, y + pad), Theme::u32(c.text), tr("Stärkeleiter"));
        const float labelY = narrow_ ? y + pad + 26 * s : y + pad - 2 * s;  // Handy: "Du"-Etikett unter dem Titel
        int hi = 2400;
        for (const BotProfile& p : profiles_) hi = std::max(hi, estimatedBotElo(p, sf_on) + 100);
        hi = (hi + 199) / 200 * 200;
        const int lo = 400;
        const float ax0 = pf.x0 + pad + 20 * s, ax1 = pf.x0 + mainW - pad - 20 * s, ay = y + h - 40 * s;
        auto xAt = [&](int elo) { return ax0 + (ax1 - ax0) * static_cast<float>(std::clamp(elo, lo, hi) - lo) / (hi - lo); };
        dl->AddLine(ImVec2(ax0, ay), ImVec2(ax1, ay), Theme::u32(c.ink), 1.5f * s);
        for (int e = lo; e <= hi; e += 400) {
            dl->AddLine(ImVec2(xAt(e), ay), ImVec2(xAt(e), ay + 6 * s), Theme::u32(c.ink), 1.5f * s);
            const std::string t = std::to_string(e);
            const float tw = f->CalcTextSizeA(12.5f * s, FLT_MAX, 0.0f, t.c_str()).x;
            dl->AddText(f, 12.5f * s, ImVec2(xAt(e) - tw * 0.5f, ay + 9 * s), Theme::u32(c.textMuted), t.c_str());
        }
        // du
        const float you = xAt(player_.rating);
        dl->AddLine(ImVec2(you, labelY + 20 * s), ImVec2(you, ay), Theme::u32(c.accent), 3.0f * s);
        const std::string youT = tr("Du ") + std::to_string(player_.rating);
        const ImVec2 yt = sf->CalcTextSizeA(14 * s, FLT_MAX, 0.0f, youT.c_str());
        const ImVec2 l0(std::clamp(you - yt.x * 0.5f - 8 * s, pf.x0 + pad, pf.x0 + mainW - pad - yt.x - 16 * s), labelY);
        theme_.box(dl, l0, ImVec2(l0.x + yt.x + 16 * s, l0.y + yt.y + 8 * s), c.accent, 1.5f);
        dl->AddText(sf, 14 * s, ImVec2(l0.x + 8 * s, l0.y + 4 * s), Theme::u32(c.accentText), youT.c_str());
        // Bots, abwechselnd in zwei Reihen, damit nahe Werte sich nicht ueberdecken
        std::vector<size_t> order(profiles_.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return estimatedBotElo(profiles_[a], sf_on) < estimatedBotElo(profiles_[b], sf_on);
        });
        const float r = 17 * s;
        for (size_t k = 0; k < order.size(); ++k) {
            const BotProfile& p = profiles_[order[k]];
            const float x = xAt(estimatedBotElo(p, sf_on));
            const float cy = (k % 2 == 0) ? ay - 26 * s : ay - 68 * s;
            dl->AddLine(ImVec2(x, cy + r), ImVec2(x, ay), Theme::u32(c.ink, 0.6f), 1.0f * s);
            drawBotAvatar(dl, ImVec2(x, cy), r, &p);
            const bool sel = selectedProfile_ == static_cast<int>(order[k]);
            dl->AddCircle(ImVec2(x, cy), r + 1.5f * s, Theme::u32(sel ? c.accent : c.ink), 0, (sel ? 3.0f : 1.5f) * s);
            if (ImGui::IsMouseHoveringRect(ImVec2(x - r, cy - r), ImVec2(x + r, cy + r))) {
                ImGui::SetTooltip("%s  %d", p.displayName(english()).c_str(), estimatedBotElo(p, sf_on));
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) startAgainst(static_cast<int>(order[k]));
            }
        }
        y += h + gap;
    }

    // --- Karten ------------------------------------------------------------------------------
    if (!(narrow_ && editing)) {
        const int cols = std::max(1, static_cast<int>((mainW + gap) / (300 * s + gap)));
        const float cardW = (mainW - (cols - 1) * gap) / cols;
        // Handy: kompakte Karten (ohne Messbalken) – die Liste wird viel kuerzer; Details zeigt das Zahnrad
        const bool compact = narrow_;
        const float cardH = compact ? 136 * s : 262 * s;
        const size_t n = profiles_.size() + 1;  // + "eigenen Bot anlegen"
        for (size_t i = 0; i < n; ++i) {
            const float cx = pf.x0 + (i % cols) * (cardW + gap);
            const float cy = y + (i / cols) * (cardH + gap);
            const ImVec2 a(cx, cy), b(cx + cardW, cy + cardH);
            ImGui::SetCursorScreenPos(a);
            ImGui::PushID(static_cast<int>(i));
            ImGui::SetNextItemAllowOverlap();  // das Zahnrad liegt auf der Karte
            const bool clicked = ImGui::InvisibleButton("##card", ImVec2(cardW, cardH));
            const bool hovered = ImGui::IsItemHovered();
            bool gear = false, gh = false;
            const float gs = 40 * s;
            if (i < profiles_.size()) {  // Zahnrad unten rechts: anpassen statt spielen
                ImGui::SetCursorScreenPos(ImVec2(b.x - gs - 8 * s, b.y - gs - 8 * s));
                gear = ImGui::InvisibleButton("##gear", ImVec2(gs, gs));
                gh = ImGui::IsItemHovered();
                if (gh) ImGui::SetTooltip("%s", tr("Bot anpassen"));
            }
            auto drawGear = [&]() {
                dl->AddRectFilled(ImVec2(b.x - gs - 8 * s, b.y - gs - 8 * s), ImVec2(b.x - 8 * s, b.y - 8 * s),
                                  Theme::u32(gh ? c.surfaceRaised : c.surface));
                dl->AddRect(ImVec2(b.x - gs - 8 * s, b.y - gs - 8 * s), ImVec2(b.x - 8 * s, b.y - 8 * s), Theme::u32(c.ink), 0.0f, 0,
                            1.0f * s);
                Theme::glyphCentered(dl, theme_.body, 22 * s, ImVec2(b.x - 8 * s - gs * 0.5f, b.y - 8 * s - gs * 0.5f),
                                     Theme::u32(c.text), icon::settings);
            };
            ImGui::PopID();
            if (i == profiles_.size()) {  // Neuer Bot
                theme_.box(dl, a, b, hovered ? c.surfaceRaised : c.bg, 1.5f);
                const ImVec2 ctr((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f - 16 * s);
                Theme::glyphCentered(dl, theme_.body, 44 * s, ctr, Theme::u32(c.text), icon::personAdd);
                const char* t = tr("Bot erstellen");
                const ImVec2 ts = sf->CalcTextSizeA(16 * s, FLT_MAX, 0.0f, t);
                dl->AddText(sf, 16 * s, ImVec2(ctr.x - ts.x * 0.5f, ctr.y + 34 * s), Theme::u32(c.text), t);
                if (clicked) createOwnBot();
                continue;
            }
            const BotProfile& p = profiles_[i];
            const bool sel = editing && selectedProfile_ == static_cast<int>(i);
            if (gear) {
                selectedProfile_ = static_cast<int>(i);
                botEditOpen_ = true;
                pageScroll_ = 0;  // Handy: der Editor steht oben
            } else if (clicked) {
                startAgainst(static_cast<int>(i));
            }
            theme_.box(dl, a, b, sel ? alpha(c.highlight, 0.85f) : hovered ? c.surfaceRaised : c.surface, sel ? 2.0f : 1.5f);

            // Kopf: Avatar, Name, Elo
            // Auf gelbem Grund (gewaehlt) immer dunkle Schrift, auch im dunklen Modus
            const ImVec4 txt = sel ? c.highlightText : c.text;
            const ImVec4 mut = sel ? ImVec4(c.highlightText.x, c.highlightText.y, c.highlightText.z, 0.7f) : c.textMuted;
            const ImVec4 trackBg = sel ? c.surface : c.bg;
            (void)trackBg;
            const float r = 24 * s;
            drawBotAvatar(dl, ImVec2(a.x + pad + r, a.y + pad + r), r, &p);
            dl->AddCircle(ImVec2(a.x + pad + r, a.y + pad + r), r + 1 * s, Theme::u32(c.ink), 0, 1.5f * s);
            const std::string elo = std::to_string(estimatedBotElo(p, sf_on));
            const ImVec2 es = hf->CalcTextSizeA(26 * s, FLT_MAX, 0.0f, elo.c_str());
            dl->AddText(hf, 26 * s, ImVec2(b.x - pad - es.x, a.y + pad - 2 * s), Theme::u32(txt), elo.c_str());
            dl->AddText(f, 12.5f * s, ImVec2(b.x - pad - f->CalcTextSizeA(12.5f * s, FLT_MAX, 0.0f, "Elo").x, a.y + pad + 26 * s),
                        Theme::u32(mut), "Elo");
            const float nx = a.x + pad + 2 * r + 12 * s;
            dl->PushClipRect(ImVec2(nx, a.y), ImVec2(b.x - pad - es.x - 8 * s, b.y), true);
            dl->AddText(sf, 17 * s, ImVec2(nx, a.y + pad + 4 * s), Theme::u32(txt), p.displayName(english()).c_str());
            const Rec& rr = rec[p.name];
            if (rr.w + rr.d + rr.l > 0) {
                const std::string t = tr("Du: ") + std::to_string(rr.w) + "-" + std::to_string(rr.d) + "-" + std::to_string(rr.l);
                dl->AddText(f, 13.5f * s, ImVec2(nx, a.y + pad + 28 * s), Theme::u32(mut), t.c_str());
            }
            dl->PopClipRect();

            // Beschreibung (hoechstens drei Zeilen, Handy zwei – neben dem Zahnrad)
            float ty = a.y + pad + 2 * r + 12 * s;
            const int descLines = compact ? 2 : 3;
            const float descW = cardW - 2 * pad - (compact ? gs + 6 * s : 0.0f);
            const float lineH = f->CalcTextSizeA(14 * s, FLT_MAX, 0.0f, "Ag").y;
            dl->PushClipRect(ImVec2(a.x + pad, ty), ImVec2(a.x + pad + descW, ty + descLines * lineH - 1 * s), true);  // nur ganze Zeilen
            dl->AddText(f, 14 * s, ImVec2(a.x + pad, ty), Theme::u32(txt), p.displayDescription(english()).c_str(), nullptr, descW);
            dl->PopClipRect();
            if (compact) {
                drawGear();
                continue;
            }
            ty += 3 * 18 * s + 10 * s;

            // Stilwerte als kleine Messbalken; Beschriftung so breit wie die laengste
            float lw = 0;
            for (const char* l : {tr("Stil"), tr("Zufall"), tr("Patzer"), tr("Tempo")})
                lw = std::max(lw, f->CalcTextSizeA(13 * s, FLT_MAX, 0.0f, l).x + 12 * s);
            auto meter = [&](const char* label, float v, bool centered, const std::string& val) {
                const float lx = a.x + pad;
                const float bx0 = lx + lw, bx1 = b.x - pad - 92 * s;
                dl->AddText(f, 13 * s, ImVec2(lx, ty - 1 * s), Theme::u32(mut), label);
                const ImVec2 m0(bx0, ty + 2 * s), m1(bx1, ty + 12 * s);
                dl->AddRectFilled(m0, m1, Theme::u32(trackBg));
                if (centered) {
                    const float mid = (m0.x + m1.x) * 0.5f;
                    const float x = mid + (m1.x - mid) * std::clamp(v, -1.0f, 1.0f);
                    dl->AddRectFilled(ImVec2(std::min(mid, x), m0.y), ImVec2(std::max(mid, x), m1.y), Theme::u32(c.accent));
                    dl->AddLine(ImVec2(mid, m0.y - 3 * s), ImVec2(mid, m1.y + 3 * s), Theme::u32(c.ink), 1.5f * s);
                } else {
                    dl->AddRectFilled(m0, ImVec2(m0.x + (m1.x - m0.x) * std::clamp(v, 0.0f, 1.0f), m1.y), Theme::u32(c.accent));
                }
                dl->AddRect(m0, m1, Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
                dl->AddText(f, 13 * s, ImVec2(bx1 + 8 * s, ty - 1 * s), Theme::u32(txt), val.c_str());
                ty += 24 * s;
            };
            const float ag = static_cast<float>(p.aggression);
            meter(tr("Stil"), ag, true, ag < -0.15f ? tr("vorsichtig") : ag > 0.15f ? tr("aggressiv") : tr("ausgewogen"));
            meter(tr("Zufall"), static_cast<float>(p.randomness / 150.0), false,
                  std::to_string(static_cast<int>(std::lround(p.randomness))) + " cp");
            meter(tr("Patzer"), static_cast<float>(p.blunderChance / 0.3), false,
                  std::to_string(static_cast<int>(std::lround(p.blunderChance * 100))) + " %");
            std::string tempo = tr(tempoModeName(p.tempo.mode));
            if (p.tempo.mode == TempoMode::Human) tempo += "  " + seconds(p.tempo.minMs) + "–" + seconds(p.tempo.maxMs) + " s";
            if (p.tempo.mode == TempoMode::Fixed) tempo += "  " + seconds(p.tempo.minMs) + " s";
            dl->AddText(f, 13 * s, ImVec2(a.x + pad, ty - 1 * s), Theme::u32(mut), tr("Tempo"));
            dl->AddText(f, 13 * s, ImVec2(a.x + pad + lw, ty - 1 * s), Theme::u32(txt), tempo.c_str());
            drawGear();
        }
        y += ((n + cols - 1) / cols) * (cardH + gap);
    }

    // --- Rechts (Handy: darunter): gewaehlter Bot mit Editor ---------------------------------------
    const float sideX = narrow_ ? pf.x0 : pf.x0 + mainW + gap;
    const float sideY = narrow_ ? y : pf.y;
    float sideBottom = sideY;
    if (editing) {
        const BotProfile& p = profiles_[static_cast<size_t>(selectedProfile_)];
        ImGui::SetCursorScreenPos(ImVec2(sideX, sideY));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, c.surface);
        ImGui::BeginChild("##boted", ImVec2(sideW, 0),
                          ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
        if (ImGui::Button((std::string(icon::close) + "  " + tr("Fertig")).c_str(), ImVec2(narrow_ ? -FLT_MIN : 0, 36 * s)))
            botEditOpen_ = false;
        {
            ImDrawList* sdl = ImGui::GetWindowDrawList();
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const float r = 30 * s;
            drawBotAvatar(sdl, ImVec2(p0.x + r, p0.y + r), r, &p);
            sdl->AddCircle(ImVec2(p0.x + r, p0.y + r), r + 1 * s, Theme::u32(c.ink), 0, 1.5f * s);
            sdl->AddText(hf, 24 * s, ImVec2(p0.x + 2 * r + 14 * s, p0.y + 4 * s), Theme::u32(c.text), p.displayName(english()).c_str());
            const std::string elo = std::to_string(estimatedBotElo(p, sf_on)) + tr(" Elo (geschätzt)");
            sdl->AddText(f, 14 * s, ImVec2(p0.x + 2 * r + 14 * s, p0.y + 36 * s), Theme::u32(c.textMuted), elo.c_str());
            ImGui::Dummy(ImVec2(0, 2 * r + 10 * s));
            ImGui::PushFont(theme_.strong, 0.0f);
            const std::string label = std::string(icon::start) + "  " + tr("Gegen ") + p.displayName(english()) + tr(" spielen");
            if (primaryButton(label.c_str(), ImVec2(-FLT_MIN, 48 * s))) startAgainst(selectedProfile_);
            ImGui::PopFont();
            sectionTitle(tr("Anpassen"));
            botEditor();
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
        sideBottom = ImGui::GetItemRectMax().y + gap;
    }
    pf.y = std::max(y, sideBottom);
    pageEnd(pf);
}

// ===========================================================================
// Training: Uebersicht mit Karteikasten, Fehlerarten und Aufgaben-Karten; Eroeffnungen als Karten
// ===========================================================================

void GuiApp::pageTraining() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    ImFont* f = ImGui::GetFont();
    const long long now = static_cast<long long>(std::time(nullptr));
    const auto due = duePuzzles(training_, now);
    const size_t total = training_.puzzles.size();

    PageFrame pf = pageHeader(tr("Training"), tr("Aufgaben aus deinen eigenen Fehlern und Eröffnungen zum Üben."));
    const float gap = 16 * s, pad = 16 * s;
    float y = pf.y;

    // Reiter als Chips
    {
        const char* tabs[2] = {tr("Aufgaben"), tr("Eröffnungen")};
        float x = pf.x0;
        for (int i = 0; i < 2; ++i) {
            const std::string id = "##ttab" + std::to_string(i);
            if (chip(id.c_str(), tabs[i], trainTab_ == i, ImVec2(x, y), 36.0f * s)) trainTab_ = i;
            x += chipWidth(tabs[i]) + 8 * s;
        }
        y += 36 * s + gap;
    }

    if (trainTab_ == 0) {
        // --- Reihe 1: faellig | Karteikasten | Fehlerarten ------------------------------------
        const float h = 250 * s;
        // Handy: drei Kaesten untereinander, sonst nebeneinander
        const float w1 = narrow_ ? pf.W : 300 * s;
        const float w3 = narrow_ ? pf.W : std::clamp(pf.W * 0.32f, 280 * s, 400 * s);
        const float w2 = narrow_ ? pf.W : pf.W - w1 - w3 - 2 * gap;
        const float x2 = narrow_ ? pf.x0 : pf.x0 + w1 + gap, x3 = narrow_ ? pf.x0 : x2 + w2 + gap;
        const float y2 = narrow_ ? y + h + gap : y, y3 = narrow_ ? y + 2 * (h + gap) : y;
        {
            const ImVec2 a(pf.x0, y), b(pf.x0 + w1, y + h);
            theme_.box(dl, a, b, c.surface);
            const std::string big = std::to_string(due.size());
            dl->AddText(hf, 64 * s, ImVec2(a.x + pad, a.y + 8 * s), Theme::u32(due.empty() ? c.text : c.accent), big.c_str());
            dl->AddText(sf, 17 * s, ImVec2(a.x + pad, a.y + 84 * s), Theme::u32(c.text),
                        due.size() == 1 ? tr("Aufgabe fällig") : tr("Aufgaben fällig"));
            const std::string sub = tr("von ") + std::to_string(total) + tr(" aus deinen Partien");
            dl->AddText(f, 14 * s, ImVec2(a.x + pad, a.y + 108 * s), Theme::u32(c.textMuted), sub.c_str());
            ImGui::SetCursorScreenPos(ImVec2(a.x + pad, a.y + 140 * s));
            ImGui::BeginDisabled(total == 0);
            ImGui::PushFont(theme_.strong, 0.0f);
            const char* label = !due.empty() ? tr("Aufgaben lösen") : tr("Nächste Aufgabe vorziehen");
            if (primaryButton((std::string(icon::start) + "  " + label).c_str(), ImVec2(w1 - 2 * pad, 46 * s))) startPuzzle();
            ImGui::PopFont();
            ImGui::EndDisabled();
            ImGui::SetCursorScreenPos(ImVec2(a.x + pad, a.y + 196 * s));
            if (harvestRunning()) {
                const int done = harvestDone_->load();
                const std::string pl = std::to_string(std::min(done + 1, harvestTotal_)) + " / " + std::to_string(harvestTotal_);
                ImGui::ProgressBar(harvestTotal_ ? static_cast<float>(done) / harvestTotal_ : 0.0f, ImVec2(w1 - 2 * pad, 0),
                                   pl.c_str());
            } else if (const size_t open = harvestCandidates().size(); open > 0) {
                ImGui::BeginDisabled(engineBusy());
                const std::string hl = std::string(icon::history) + "  " + tr("Aus ") + std::to_string(open) + tr(" Partien sammeln");
                if (ImGui::Button(hl.c_str(), ImVec2(w1 - 2 * pad, 38 * s))) startHarvest();
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", tr("Stockfish wertet deine älteren Partien aus; jeder Fehler wird zur Aufgabe. Jede Partie wird nur einmal ausgewertet."));
            }
        }
        {
            // Karteikasten als Saeulen: wie viele Aufgaben in welchem Fach liegen
            const ImVec2 a(x2, y2), b(a.x + w2, a.y + h);
            theme_.box(dl, a, b);
            dl->AddText(sf, 16 * s, ImVec2(a.x + pad, a.y + pad), Theme::u32(c.text), tr("Karteikasten"));
            int boxes[6] = {};
            for (const Puzzle& p : training_.puzzles) ++boxes[std::clamp(p.box, 0, 5)];
            const int maxB = std::max(1, *std::max_element(boxes, boxes + 6));
            const char* names[6] = {tr("neu"), tr("1 Tag"), tr("3 Tage"), tr("1 Woche"), tr("3 Wochen"), tr("sitzt")};
            const float slot = (w2 - 2 * pad) / 6;
            const float base = b.y - pad - 22 * s, topY = a.y + pad + 40 * s;
            for (int i = 0; i < 6; ++i) {
                const float bw = slot * 0.62f;
                const float x = a.x + pad + slot * i + (slot - bw) * 0.5f;
                const float hh = (base - topY) * static_cast<float>(boxes[i]) / maxB;
                const ImVec4 col = i == 0 ? c.accent : i == 5 ? c.qBest : alpha(c.highlight, 0.5f + 0.1f * i);
                if (boxes[i] > 0) theme_.box(dl, ImVec2(x, base - hh), ImVec2(x + bw, base), col, 1.5f);
                const std::string v = std::to_string(boxes[i]);
                const ImVec2 vs = hf->CalcTextSizeA(18 * s, FLT_MAX, 0.0f, v.c_str());
                dl->AddText(hf, 18 * s, ImVec2(x + (bw - vs.x) * 0.5f, base - hh - vs.y - 2 * s), Theme::u32(c.text), v.c_str());
                const ImVec2 ns = f->CalcTextSizeA(12.5f * s, FLT_MAX, 0.0f, names[i]);
                dl->AddText(f, 12.5f * s, ImVec2(x + (bw - ns.x) * 0.5f, base + 5 * s), Theme::u32(c.textMuted), names[i]);
            }
            dl->AddLine(ImVec2(a.x + pad, base), ImVec2(b.x - pad, base), Theme::u32(c.ink), 1.5f * s);
        }
        {
            const ImVec2 a(x3, y3), b(a.x + w3, a.y + h);
            theme_.box(dl, a, b);
            dl->AddText(sf, 16 * s, ImVec2(a.x + pad, a.y + pad), Theme::u32(c.text), tr("Deine häufigsten Fehler"));
            std::map<std::string, int> themes;
            for (const Puzzle& p : training_.puzzles) ++themes[p.theme];
            std::vector<std::pair<std::string, int>> sorted(themes.begin(), themes.end());
            std::sort(sorted.begin(), sorted.end(), [](const auto& l, const auto& r) { return l.second > r.second; });
            if (sorted.size() > 5) sorted.resize(5);
            float ry = a.y + pad + 38 * s;
            if (sorted.empty()) dl->AddText(f, 14 * s, ImVec2(a.x + pad, ry), Theme::u32(c.textMuted), tr("Noch keine Daten."));
            for (const auto& [name, n] : sorted) {
                const float fullW = w3 - 2 * pad;
                const std::string cnt = std::to_string(n) + "×";
                const float cw = f->CalcTextSizeA(14 * s, FLT_MAX, 0.0f, cnt.c_str()).x;
                dl->AddText(f, 14 * s, ImVec2(a.x + pad, ry), Theme::u32(c.text), tr(name).c_str());
                dl->AddText(f, 14 * s, ImVec2(a.x + pad + fullW - cw, ry), Theme::u32(c.textMuted), cnt.c_str());
                const float frac = static_cast<float>(n) / static_cast<float>(sorted.front().second);
                const ImVec2 m0(a.x + pad, ry + 21 * s), m1(a.x + pad + fullW, ry + 29 * s);
                dl->AddRectFilled(m0, ImVec2(m0.x + fullW * frac, m1.y), Theme::u32(c.qMistake));
                dl->AddRect(m0, m1, Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
                ry += 38 * s;
            }
        }
        y += narrow_ ? 3 * (h + gap) : h + gap;

        // --- Verlauf: geloest / nicht geloest je Tag, Linie = wie viele sitzen ---------------------
        drawTrainingProgress(ImVec2(pf.x0, y), ImVec2(pf.x0 + pf.W, y + 220 * s));
        y += 220 * s + gap;

        // --- Aufgaben als Karten: faellige zuerst ---------------------------------------------------
        if (total == 0) {
            const float eh = 120 * s;
            theme_.box(dl, ImVec2(pf.x0, y), ImVec2(pf.x0 + pf.W, y + eh));
            dl->AddText(f, 15 * s, ImVec2(pf.x0 + pad, y + pad), Theme::u32(c.text),
                        tr("Noch keine Aufgaben. Sobald eine deiner Partien analysiert ist, wird jeder Fehler und Patzer zu einer Aufgabe: Finde den Zug, den du hättest spielen sollen. Was du löst, kommt erst nach Tagen wieder, was nicht klappt, schon bald."),
                        nullptr, pf.W - 2 * pad);
            y += eh + gap;
        } else {
            std::vector<size_t> list(due.begin(), due.end());
            for (size_t i = 0; i < total && list.size() < 12; ++i)
                if (std::find(list.begin(), list.end(), i) == list.end()) list.push_back(i);
            if (list.size() > 12) list.resize(12);
            dl->AddText(sf, 17 * s, ImVec2(pf.x0, y), Theme::u32(c.text), tr("Aufgaben"));
            y += 32 * s;
            const int cols = std::max(2, static_cast<int>((pf.W + gap) / (220 * s + gap)));
            const float cw = (pf.W - (cols - 1) * gap) / cols;
            const float board = cw - 2 * 10 * s;
            const float ch = 10 * s + board + 74 * s;
            for (size_t k = 0; k < list.size(); ++k) {
                const size_t idx = list[k];
                const Puzzle& pz = training_.puzzles[idx];
                const ImVec2 a(pf.x0 + (k % cols) * (cw + gap), y + (k / cols) * (ch + gap)), b(a.x + cw, a.y + ch);
                ImGui::SetCursorScreenPos(a);
                ImGui::PushID(static_cast<int>(idx));
                const bool clicked = ImGui::InvisibleButton("##pz", ImVec2(cw, ch));
                const bool hovered = ImGui::IsItemHovered();
                ImGui::PopID();
                const bool isDue = std::find(due.begin(), due.end(), idx) != due.end();
                theme_.box(dl, a, b, hovered ? c.surfaceRaised : c.surface, hovered ? 2.0f : 1.5f);
                if (!ImGui::IsRectVisible(a, b)) continue;
                try {
                    const Position pos = fromFen(PieceRegistry::standard(), pz.fen);
                    drawMiniBoard(dl, pos, ImVec2(a.x + 10 * s, a.y + 10 * s), board);
                    const char* side = pos.sideToMove() == Color::White ? tr("Weiß am Zug") : tr("Schwarz am Zug");
                    dl->AddText(f, 13 * s, ImVec2(a.x + 10 * s, a.y + 18 * s + board + 28 * s), Theme::u32(c.textMuted), side);
                } catch (const std::exception&) {
                }
                dl->PushClipRect(a, ImVec2(b.x - 10 * s, b.y), true);
                dl->AddText(sf, 15 * s, ImVec2(a.x + 10 * s, a.y + 16 * s + board), Theme::u32(c.text), tr(pz.theme).c_str());
                dl->PopClipRect();
                if (isDue) {  // Faellig-Marke oben rechts
                    const char* t = tr("fällig");
                    const ImVec2 ts = f->CalcTextSizeA(12.5f * s, FLT_MAX, 0.0f, t);
                    const ImVec2 m0(b.x - 10 * s - ts.x - 12 * s, a.y + 16 * s);
                    theme_.box(dl, m0, ImVec2(m0.x + ts.x + 12 * s, m0.y + ts.y + 6 * s), c.accent, 1.0f);
                    dl->AddText(f, 12.5f * s, ImVec2(m0.x + 6 * s, m0.y + 3 * s), Theme::u32(c.accentText), t);
                }
                if (hovered) ImGui::SetTooltip("%s", displaySource(pz.source).c_str());
                if (clicked) startPuzzle(static_cast<int>(idx));
            }
            y += ((list.size() + cols - 1) / cols) * (ch + gap);
        }
    } else {
        // --- Eroeffnungen als Karten mit der Stellung am Ende der Linie ----------------------------
        const auto& all = openings();
        if (openingPos_.size() != all.size()) {
            openingPos_.clear();
            for (const Opening& o : all) {
                Position pos = Game().position();
                for (const std::string& san : o.moves)
                    if (auto m = parseMove(pos, san)) pos.makeMove(*m);
                openingPos_.push_back(pos);
            }
        }
        ImGui::SetCursorScreenPos(ImVec2(pf.x0, y));
        // Handy: Suchfeld ueber die ganze Breite, Chips darunter
        const float searchW = narrow_ ? pf.W : std::min(360 * s, pf.W * 0.4f);
        ImGui::SetNextItemWidth(searchW);
        ImGui::InputTextWithHint("##opfilter", tr("Suchen, z. B. Sizilianisch"), openingFilter_, sizeof(openingFilter_));
        {
            const char* chips[4] = {tr("Alle"), tr("Für Weiß"), tr("Für Schwarz"), tr("Geübt")};
            float x = narrow_ ? pf.x0 : pf.x0 + searchW + 14 * s;
            const float cy = narrow_ ? y + ImGui::GetFrameHeight() + 8 * s : y + 1 * s;
            for (int i = 0; i < 4; ++i) {
                const std::string id = "##os" + std::to_string(i);
                if (chip(id.c_str(), chips[i], openingSide_ == i, ImVec2(x, cy), ImGui::GetFrameHeight() - 2 * s)) openingSide_ = i;
                x += chipWidth(chips[i]) + 8 * s;
            }
        }
        y += ImGui::GetFrameHeight() + gap + (narrow_ ? ImGui::GetFrameHeight() + 8 * s : 0.0f);
        const std::string filter = lowerAscii(openingFilter_);
        std::vector<size_t> list;
        for (size_t i = 0; i < all.size(); ++i) {
            const Opening& o = all[i];
            if (o.moves.size() < 3) continue;  // erste Zuege allein sind keine Uebung
            if (!filter.empty() && lowerAscii(o.name).find(filter) == std::string::npos &&
                lowerAscii(o.nameEn).find(filter) == std::string::npos)
                continue;
            if (openingSide_ == 1 && o.forBlack) continue;
            if (openingSide_ == 2 && !o.forBlack) continue;
            if (openingSide_ == 3 && !training_.openingRuns.count(o.name)) continue;
            list.push_back(i);
        }
        if (list.empty()) dl->AddText(f, 15 * s, ImVec2(pf.x0, y), Theme::u32(c.textMuted), tr("Keine Eröffnung passt zur Suche."));
        const int cols = std::max(2, static_cast<int>((pf.W + gap) / (210 * s + gap)));
        const float cw = (pf.W - (cols - 1) * gap) / cols;
        const float board = cw - 2 * 10 * s;
        const float ch = 10 * s + board + 92 * s;
        for (size_t k = 0; k < list.size(); ++k) {
            const size_t i = list[k];
            const Opening& o = all[i];
            const ImVec2 a(pf.x0 + (k % cols) * (cw + gap), y + (k / cols) * (ch + gap)), b(a.x + cw, a.y + ch);
            ImGui::SetCursorScreenPos(a);
            ImGui::PushID(static_cast<int>(i));
            const bool clicked = ImGui::InvisibleButton("##op", ImVec2(cw, ch));
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            if (clicked) startOpeningDrill(i);
            if (!ImGui::IsRectVisible(a, b)) continue;
            theme_.box(dl, a, b, hovered ? c.surfaceRaised : c.surface, hovered ? 2.0f : 1.5f);
            drawMiniBoard(dl, openingPos_[i], ImVec2(a.x + 10 * s, a.y + 10 * s), board);
            float ty = a.y + 16 * s + board;
            // Farbe als Scheibe + Name (zwei Zeilen)
            dl->AddCircleFilled(ImVec2(a.x + 16 * s, ty + 9 * s), 6 * s, Theme::u32(o.forBlack ? c.blackFill : c.whiteFill));
            dl->AddCircle(ImVec2(a.x + 16 * s, ty + 9 * s), 6 * s, Theme::u32(c.ink), 0, 1.2f * s);
            dl->PushClipRect(ImVec2(a.x, ty), ImVec2(b.x - 8 * s, ty + 40 * s), true);
            dl->AddText(sf, (narrow_ ? 12.5f : 14.5f) * s, ImVec2(a.x + 28 * s, ty), Theme::u32(c.text), o.displayName(english()).c_str(),
                        nullptr, cw - 38 * s);
            dl->PopClipRect();
            ty += 44 * s;
            const auto runIt = training_.openingRuns.find(o.name);
            const int runs = runIt == training_.openingRuns.end() ? 0 : runIt->second;
            const auto cleanIt = training_.openingClean.find(o.name);
            const int clean = cleanIt == training_.openingClean.end() ? 0 : cleanIt->second;
            const std::string meta = std::to_string((o.moves.size() + 1) / 2) + tr(" Züge") +
                                     (runs ? "   " + std::to_string(clean) + "/" + std::to_string(runs) + tr(" fehlerfrei") : std::string());
            dl->AddText(f, 13 * s, ImVec2(a.x + 10 * s, ty), Theme::u32(c.textMuted), meta.c_str());
            // Fortschritt als Ring: fuellt sich mit fehlerfreien Durchgaengen, bei 3 = "sitzt" (gruen)
            {
                const ImVec2 rc(b.x - 26 * s, b.y - 26 * s);
                const float rr = 15 * s, thick = 7 * s;
                dl->AddCircle(rc, rr, Theme::u32(c.bg), 40, thick);
                const float frac = std::min(1.0f, clean / 3.0f);
                if (frac > 0) {
                    dl->PathArcTo(rc, rr, -1.5707963f, -1.5707963f + 6.2831853f * frac, 40);
                    dl->PathStroke(Theme::u32(clean >= 3 ? c.qBest : c.accent), ImDrawFlags_None, thick);
                }
                dl->AddCircle(rc, rr + thick * 0.5f, Theme::u32(c.ink), 40, 1.2f * s);
                dl->AddCircle(rc, rr - thick * 0.5f, Theme::u32(c.ink), 40, 1.2f * s);
                const std::string t = clean >= 3 ? std::string(icon::checkPlain) : std::to_string(std::min(clean, 3)) + "/3";
                const ImVec2 ts = f->CalcTextSizeA(11 * s, FLT_MAX, 0.0f, t.c_str());
                dl->AddText(f, 11 * s, ImVec2(rc.x - ts.x * 0.5f, rc.y - ts.y * 0.5f), Theme::u32(c.text), t.c_str());
            }
            if (hovered) ImGui::SetTooltip("%s", tr("Klick startet die Übung"));
        }
        y += ((list.size() + cols - 1) / cols) * (ch + gap);
    }
    pf.y = y;
    pageEnd(pf);
}

// ===========================================================================
// Einstellungen: drei Spalten statt einer langen Liste
// ===========================================================================

void GuiApp::pageSettings() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    PageFrame pf = pageHeader(tr("Einstellungen"), tr("Alles gilt sofort und wird automatisch gespeichert."));
    const float gap = 16 * s;
    const int cols = narrow_ ? 1 : pf.W > 1050 * s ? 3 : 2;  // Handy: eine Spalte
    const float colW = (pf.W - (cols - 1) * gap) / cols;
    float bottom = pf.y;
    float colY[3] = {pf.y, pf.y, pf.y};
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.surface);
    for (int part = 0; part < 3; ++part) {
        const int col = cols == 3 ? part : cols == 2 ? std::min(part, 1) : 0;
        ImGui::SetCursorScreenPos(ImVec2(pf.x0 + col * (colW + gap), colY[col]));
        const std::string id = "##setcol" + std::to_string(part);
        ImGui::BeginChild(id.c_str(), ImVec2(colW, 0),
                          ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
        settingsPart(part);
        ImGui::EndChild();
        colY[col] = ImGui::GetItemRectMax().y + gap;
        bottom = std::max(bottom, colY[col]);
    }
    ImGui::PopStyleColor();
    pf.y = bottom;
    pageEnd(pf);
}

}  // namespace chess::ui
