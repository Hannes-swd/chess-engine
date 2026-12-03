// Handy-Layout (schmales Hochformat, z. B. Android):
//   oben    schmale Leiste mit Logo und Elo
//   Mitte   ganze Seite – oder Brett oben und das Panel darunter (Spielen, Analyse, Aufgabe)
//   unten   Navigation: Start, Spielen, Analyse, Training, Mehr (Bots, Partien, Statistik, Plugins, Einstellungen)
// Scrollen per Wischen, Zurueck-Taste geht eine Ebene zurueck.

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "app/environment.hpp"
#include "core/fen.hpp"
#include "core/notation.hpp"
#include "core/openings.hpp"
#include "ui/gui_internal.hpp"
#include "ui/icons.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <set>

namespace chess::ui {

namespace {

bool inMore(Mode m) {
    return m == Mode::Games || m == Mode::Stats || m == Mode::Plugins || m == Mode::Settings;
}

}  // namespace

// ===========================================================================
// Wischen zum Scrollen (Touch hat kein Mausrad)
// ===========================================================================

// Wie bei nativen Apps: der Inhalt klebt am Finger, und nach dem Loslassen gleitet er mit
// dem letzten Tempo weiter und bremst sanft ab. Ein Tippen waehrend des Gleitens haelt ihn an.
void GuiApp::touchScroll() {
    if (!narrow_) return;
    ImGuiIO& io = ImGui::GetIO();
    ImGuiWindow* win = ImGui::GetCurrentWindow();
    const unsigned id = win->ID;
    TouchScroll& st = touchScrolls_[id];
    const float s = theme_.scale;
    const float dt = std::clamp(io.DeltaTime, 1.0f / 240.0f, 1.0f / 20.0f);
    const float maxY = ImGui::GetScrollMaxY();

    // Neuer Finger: das innerste scrollbare Fenster unter dem Finger bekommt den Wisch
    // (Kindfenster rufen das vor ihren Eltern auf). Die Maus-Position statt "hovered", weil
    // ImGui bei Touch das Fenster unter dem Finger erst ein Bild spaeter kennt.
    static int clickFrame = -1;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (clickFrame != ImGui::GetFrameCount()) {
            clickFrame = ImGui::GetFrameCount();
            touchOwner_ = 0;
        }
        const bool inside = win->Rect().Contains(io.MouseClickedPos[0]);
        if (touchOwner_ == 0 && inside && maxY > 0) touchOwner_ = id;
        if (inside) {
            st.scrolling = false;
            st.vel = 0;
            if (st.flinging) st.scrolling = true;  // Tippen stoppt nur das Gleiten, loest nichts aus
            st.flinging = false;
            st.anchorMouse = io.MousePos.y;
            st.anchorScroll = ImGui::GetScrollY();
        }
    }

    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if (touchOwner_ != id) return;
        const ImVec2 drag = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f);
        if (!st.scrolling) {
            // Nur senkrechtes Wischen scrollt; waagrecht bleibt fuer Regler und Figuren
            if (std::abs(drag.y) < 8 * s || std::abs(drag.y) < std::abs(drag.x) * 1.3f) return;
            st.scrolling = true;
            st.anchorMouse = io.MousePos.y;  // ab hier ohne Sprung mitgehen
            st.anchorScroll = ImGui::GetScrollY();
            st.vel = 0;
        }
        const float target = std::clamp(st.anchorScroll - (io.MousePos.y - st.anchorMouse), 0.0f, maxY);
        ImGui::SetScrollY(target);
        // Tempo glaetten: Touch-Ereignisse kommen unregelmaessig
        const float v = -io.MouseDelta.y / dt;
        st.vel = st.vel * 0.6f + v * 0.4f;
        // Was beim Antippen "gedrueckt" wurde, soll beim Loslassen nicht ausgeloest werden
        if (ImGui::GetActiveID() != 0) ImGui::ClearActiveID();
        return;
    }

    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && touchOwner_ == id && st.scrolling) {
        st.scrolling = false;
        const float maxVel = 7000 * s;
        st.vel = std::clamp(st.vel, -maxVel, maxVel);
        st.flinging = std::abs(st.vel) > 120 * s;
        st.pos = ImGui::GetScrollY();
    }
    touchScrollY_ = 0;

    if (st.flinging) {
        st.pos += st.vel * dt;
        if (st.pos <= 0 || st.pos >= maxY) {
            st.pos = std::clamp(st.pos, 0.0f, maxY);
            st.flinging = false;
        }
        ImGui::SetScrollY(st.pos);
        st.vel *= std::exp(-2.6f * dt);  // sanft abbremsen
        if (std::abs(st.vel) < 25 * s) st.flinging = false;
    }
}

bool GuiApp::handleBack() {
    if (moreOpen_) {
        moreOpen_ = false;
        return true;
    }
    if (zen_) {
        zen_ = false;
        return true;
    }
    if (preview_) {
        preview_.reset();
        return true;
    }
    if (mode_ == Mode::Plugins && pluginDetailOpen_) {
        pluginDetailOpen_ = false;
        return true;
    }
    if (mode_ == Mode::Training && drill_) {
        drill_.reset();
        return true;
    }
    if (mode_ == Mode::Practice && practice_.kind != PracticeKind::None) {
        practice_.kind = PracticeKind::None;
        drill_.reset();  // zurueck auf die Unterseite der Kategorie
        return true;
    }
    if (mode_ == Mode::Practice && practiceCat_ >= 0) {  // Unterseite -> Uebersicht
        practiceCat_ = -1;
        return true;
    }
    if (mode_ == Mode::Analysis && bot_ && game_.outcome().over()) {  // Analyse nach der Partie -> Ergebnis
        mode_ = Mode::Play;
        playTab_ = 1;
        view_ = -1;
        resultDismissed_ = false;
        return true;
    }
    if (mode_ != Mode::Home) {
        mode_ = Mode::Home;
        return true;
    }
    return false;
}

// ===========================================================================
// Rahmen
// ===========================================================================

void GuiApp::framePhone(ImVec2 full) {
    const float s = theme_.scale;
    const Palette& c = theme_.p();
    const float topH = zen_ ? 0.0f : 52.0f * s;
    const float navH = zen_ ? 0.0f : 64.0f * s;
    const float bodyH = full.y - topH - navH;
    const ImGuiWindowFlags still = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    const ImVec2 wp = ImGui::GetWindowPos();

    if (!zen_) {
        ImGui::SetCursorPos(ImVec2(0, 0));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, c.surface);
        ImGui::BeginChild("##top", ImVec2(full.x, topH), ImGuiChildFlags_None, still);
        drawTopBarPhone(topH);
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }

    if (isPageMode()) {
        ImGui::SetCursorPos(ImVec2(0, topH));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::BeginChild("##page", ImVec2(full.x, bodyH), ImGuiChildFlags_None);
        ImGui::PopStyleVar();
        switch (mode_) {
            case Mode::Home: drawHomePhone(); break;
            case Mode::Bots: pageBots(); break;
            case Mode::Games: pageGames(); break;
            case Mode::Stats: pageStats(); break;
            case Mode::Settings: pageSettings(); break;
            case Mode::Training: pageTraining(); break;
            case Mode::Plugins: pagePluginsPhone(); break;
            case Mode::Practice: pagePractice(); break;
            case Mode::Lan: pageLan(); break;
            default: break;
        }
        if (pageScroll_ >= 0 && ImGui::GetFrameCount() > 3) {
            ImGui::SetScrollY(pageScroll_ * s);
            pageScroll_ = -1;
        }
        touchScroll();
        ImGui::EndChild();
    } else if (mode_ == Mode::Play && playTab_ == 0 && !zen_) {
        // Neue Partie einrichten: ganze Seite, das leere Brett braucht hier niemand
        ImGui::SetCursorPos(ImVec2(0, topH));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, c.surface);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * s, 12 * s));
        ImGui::BeginChild("##panel", ImVec2(full.x, bodyH), ImGuiChildFlags_AlwaysUseWindowPadding, still);
        drawRightPanel();
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    } else {
        // Brett oben (so breit wie der Bildschirm), darunter das Panel zum Bereich
        const float barsH = 2 * (34.0f + 8.0f) * s;
        // Analyse: Brett etwas kleiner, damit Coach, Kurve und Zeiten Platz haben
        const float boardShare = mode_ == Mode::Analysis ? 0.47f : 0.60f;
        const float boardH = zen_ ? bodyH : std::min(bodyH * boardShare, full.x + barsH + 12 * s);
        ImGui::SetCursorPos(ImVec2(0, topH));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8 * s, 6 * s));
        ImGui::BeginChild("##boardarea", ImVec2(full.x, boardH), ImGuiChildFlags_AlwaysUseWindowPadding, still);
        drawBoardArea();
        ImGui::EndChild();
        ImGui::PopStyleVar();
        if (!zen_) {
            ImGui::SetCursorPos(ImVec2(0, topH + boardH));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, c.surface);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * s, 10 * s));
            ImGui::BeginChild("##panel", ImVec2(full.x, bodyH - boardH), ImGuiChildFlags_AlwaysUseWindowPadding, still);
            drawRightPanel();
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
            ImGui::GetWindowDrawList()->AddLine(ImVec2(wp.x, wp.y + topH + boardH), ImVec2(wp.x + full.x, wp.y + topH + boardH),
                                                Theme::u32(c.ink), 1.5f * s);
        }
    }

    if (!zen_) {
        ImGui::SetCursorPos(ImVec2(0, full.y - navH));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, c.surface);
        ImGui::BeginChild("##bottomnav", ImVec2(full.x, navH), ImGuiChildFlags_None, still);
        drawBottomNav(navH);
        ImGui::EndChild();
        ImGui::PopStyleColor();
        if (moreOpen_) drawMoreSheet(ImVec2(wp.x, wp.y + full.y - navH), full.x);
    }

    // Ergebnis-Fenster am Partieende: eigenes Fenster ueber dem ganzen Inhalt (nicht nur ueber dem Brett)
    if (mode_ == Mode::Play && game_.outcome().over() && isLive() && !resultDismissed_ && !zen_) {
        ImGui::SetNextWindowPos(ImVec2(wp.x, wp.y + topH));
        ImGui::SetNextWindowSize(ImVec2(full.x, bodyH));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::Begin("##resultphone", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
        ImGui::PopStyleVar();
        drawResultCard(ImVec2(wp.x, wp.y + topH), ImVec2(wp.x + full.x, wp.y + topH + bodyH));
        ImGui::End();
    }

    // Statusmeldung als gelber Streifen ueber der Navigation
    if (ImGui::GetTime() < statusUntil_ && isPageMode()) {
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        const ImVec2 ts = ImGui::CalcTextSize(status_.c_str(), nullptr, false, full.x - 48 * s);
        const ImVec2 b1(wp.x + full.x - 12 * s, wp.y + full.y - navH - 12 * s), b0(wp.x + 12 * s, b1.y - ts.y - 20 * s);
        theme_.box(fg, b0, b1, c.highlight, 1.5f);
        fg->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(b0.x + 12 * s, b0.y + 10 * s), Theme::u32(c.highlightText),
                    status_.c_str(), nullptr, full.x - 48 * s);
    }
}

void GuiApp::drawTopBarPhone(float height) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();
    const float W = ImGui::GetWindowWidth();
    const float midY = wp.y + height * 0.5f;
    dl->AddLine(ImVec2(wp.x, wp.y + height - 1), ImVec2(wp.x + W, wp.y + height - 1), Theme::u32(c.ink), 1.5f * s);
    float x = wp.x + 14 * s;
    if (theme_.pieces) {
        Theme::glyphCentered(dl, theme_.pieces, 24 * s, ImVec2(x + 10 * s, midY), Theme::u32(c.accent), "\xE2\x99\x9E");
        x += 26 * s;
    }
    ImFont* logo = theme_.display ? theme_.display : ImGui::GetFont();
    const ImVec2 ls = logo->CalcTextSizeA(20 * s, FLT_MAX, 0.0f, "CHESSENGINE");
    dl->AddText(logo, 20 * s, ImVec2(x, midY - ls.y * 0.5f), Theme::u32(c.text), "CHESSENGINE");

    // rechts: Elo mit Trend
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    const std::string elo = std::to_string(player_.rating);
    const ImVec2 es = hf->CalcTextSizeA(22 * s, FLT_MAX, 0.0f, elo.c_str());
    float xr = wp.x + W - 14 * s - es.x;
    if (player_.games > 0 && player_.lastDelta != 0) {
        const std::string d = (player_.lastDelta > 0 ? "+" : "-") + std::to_string(std::abs(player_.lastDelta));
        const ImVec2 ds = ImGui::GetFont()->CalcTextSizeA(14 * s, FLT_MAX, 0.0f, d.c_str());
        dl->AddText(ImGui::GetFont(), 14 * s, ImVec2(wp.x + W - 14 * s - ds.x, midY - ds.y * 0.5f),
                    Theme::u32(player_.lastDelta > 0 ? c.qBest : c.qBlunder), d.c_str());
        xr -= ds.x + 8 * s;
    }
    dl->AddText(hf, 22 * s, ImVec2(xr, midY - es.y * 0.5f), Theme::u32(c.text), elo.c_str());
    Theme::glyphCentered(dl, theme_.body, 22 * s, ImVec2(xr - 14 * s, midY), Theme::u32(c.accent), icon::rating);
}

void GuiApp::drawBottomNav(float height) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();
    const float W = ImGui::GetWindowWidth();
    dl->AddLine(ImVec2(wp.x, wp.y + 0.5f), ImVec2(wp.x + W, wp.y + 0.5f), Theme::u32(c.ink), 1.5f * s);
    struct Item {
        Mode mode;
        const Icon* glyph;
        const char* label;
        bool more;
    };
    // Einfach: drei Wege zum Spielen/Lernen, dazu Start und Mehr
    const Item items[] = {{Mode::Home, &icon::home, tr("Start"), false},
                          {Mode::Bots, &icon::bot, tr("Bots"), false},
                          {Mode::Analysis, &icon::analysis, tr("Analyse"), false},
                          {Mode::Practice, &icon::bolt, tr("Üben"), false},
                          {Mode::Settings, &icon::menu, tr("Mehr"), true}};
    const float w = W / 5;
    for (int i = 0; i < 5; ++i) {
        const Item& it = items[i];
        const bool same = mode_ == it.mode || (it.mode == Mode::Practice && mode_ == Mode::Training);
        const bool active = it.more ? (moreOpen_ || inMore(mode_)) : (!moreOpen_ && same);
        const ImVec2 a(wp.x + i * w, wp.y);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        const bool clicked = ImGui::InvisibleButton("##bn", ImVec2(w, height));
        ImGui::PopID();
        if (active) theme_.box(dl, ImVec2(a.x + 6 * s, a.y + 6 * s), ImVec2(a.x + w - 6 * s, a.y + height - 6 * s), c.accent, 1.5f);
        const ImU32 col = Theme::u32(active ? c.accentText : c.text);
        Theme::glyphCentered(dl, theme_.body, 24 * s, ImVec2(a.x + w * 0.5f, a.y + 22 * s), col, *it.glyph);
        ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
        // Lange Woerter ("Mehrspieler") etwas kleiner, damit sie in ihr Feld passen
        float fs = 12.5f * s;
        ImVec2 ls = sf->CalcTextSizeA(fs, FLT_MAX, 0.0f, it.label);
        if (ls.x > w - 14 * s) {
            fs *= (w - 14 * s) / ls.x;
            ls = sf->CalcTextSizeA(fs, FLT_MAX, 0.0f, it.label);
        }
        dl->AddText(sf, fs, ImVec2(a.x + (w - ls.x) * 0.5f, a.y + 40 * s + (12.5f * s - fs) * 0.5f), col, it.label);
        if (clicked) {
            if (it.more) {
                moreOpen_ = !moreOpen_;
            } else {
                moreOpen_ = false;
                if (it.mode == Mode::Practice && (mode_ == Mode::Practice || mode_ == Mode::Training)) {  // nochmal: Uebersicht
                    practice_.kind = PracticeKind::None;
                    drill_.reset();
                    practiceCat_ = -1;
                }
                mode_ = it.mode;
            }
        }
    }
}

void GuiApp::drawMoreSheet(ImVec2 bottomLeft, float width) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    struct Entry {
        Mode mode;
        const Icon* glyph;
        const char* label;
        int special;  // 0 Bereich, 1 Hell/Dunkel
    };
    std::vector<Entry> entries;
    if (gameInProgress()) entries.push_back({Mode::Play, &icon::play, tr("Laufende Partie"), 0});
    entries.push_back({Mode::Games, &icon::games, tr("Partien"), 0});
    entries.push_back({Mode::Stats, &icon::stats, tr("Statistik"), 0});
    entries.push_back({Mode::Plugins, &icon::plugin, tr("Mods"), 0});
    entries.push_back({Mode::Settings, &icon::settings, tr("Einstellungen"), 0});
    entries.push_back({Mode::Home, settings_.darkTheme ? &icon::lightMode : &icon::darkMode,
                       settings_.darkTheme ? tr("Helles Design") : tr("Dunkles Design"), 1});
    const float rowH = 54 * s;
    const int n = static_cast<int>(entries.size());
    const ImVec2 a(bottomLeft.x + 10 * s, bottomLeft.y - n * rowH - 18 * s), b(bottomLeft.x + width - 10 * s, bottomLeft.y - 8 * s);
    // Eigenes Fenster obenauf, damit Klicks hier landen und nicht im Inhalt darunter
    ImGui::SetNextWindowPos(a);
    ImGui::SetNextWindowSize(ImVec2(b.x - a.x, b.y - a.y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##more", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground);
    ImGui::PopStyleVar();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(a.x + 5 * s, a.y + 5 * s), ImVec2(b.x + 5 * s, b.y + 5 * s), Theme::u32(c.ink));
    theme_.box(dl, a, b, c.surface, 2.0f);
    for (int i = 0; i < n; ++i) {
        const Entry& e = entries[i];
        const ImVec2 r0(a.x, a.y + 9 * s + i * rowH);
        ImGui::SetCursorScreenPos(r0);
        ImGui::PushID(i);
        const bool clicked = ImGui::InvisibleButton("##more", ImVec2(b.x - a.x, rowH));
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        const bool active = e.special == 0 && mode_ == e.mode;
        if (active || hovered)
            dl->AddRectFilled(ImVec2(r0.x + 8 * s, r0.y + 3 * s), ImVec2(b.x - 8 * s, r0.y + rowH - 3 * s),
                              Theme::u32(active ? c.accent : c.surfaceRaised));
        if (i + 1 < n) dl->AddLine(ImVec2(r0.x + 16 * s, r0.y + rowH), ImVec2(b.x - 16 * s, r0.y + rowH), Theme::u32(c.border), 1.0f);
        Theme::glyphCentered(dl, theme_.body, 24 * s, ImVec2(r0.x + 36 * s, r0.y + rowH * 0.5f), Theme::u32(active ? c.accentText : c.text),
                             *e.glyph);
        ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
        dl->AddText(sf, 17 * s, ImVec2(r0.x + 62 * s, r0.y + rowH * 0.5f - 10 * s), Theme::u32(active ? c.accentText : c.text), e.label);
        if (clicked) {
            if (e.special == 1) {
                settings_.darkTheme = !settings_.darkTheme;
                applyTheme();
                saveSettings();
            } else {
                if (e.mode == Mode::Practice && mode_ == Mode::Practice) {  // nochmal: zur Uebersicht
                    practice_.kind = PracticeKind::None;
                    drill_.reset();
                    practiceCat_ = -1;
                }
                mode_ = e.mode;
            }
            moreOpen_ = false;
        }
    }
    // Tippen ausserhalb schliesst das Menue. Bei Touch nach der Position des Fingers entscheiden, nicht nach
    // "Hover": der stammt im ersten Moment noch vom vorigen Bild und wuerde jeden Tipp als "ausserhalb" werten.
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const ImVec2 m = ImGui::GetIO().MouseClickedPos[ImGuiMouseButton_Left];
        const bool inside = m.x >= a.x && m.x <= b.x && m.y >= a.y && m.y <= b.y;
        if (!inside && m.y < bottomLeft.y) moreOpen_ = false;  // in die Navigation tippen regelt drawBottomNav selbst
    }
    ImGui::End();
}

// ===========================================================================
// Startseite fuers Handy: eine Spalte
// ===========================================================================

void GuiApp::drawHomePhone() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    if (ImGui::GetTime() - gamesScannedAt_ > 4.0) scanSavedGames();
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    ImFont* f = ImGui::GetFont();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Serie wie auf der grossen Startseite
    int streak = 0;
    {
        std::set<std::string> days;
        for (const SavedGame& g : savedGames_) {
            const std::string stem = g.path.stem().string();
            if (stem.size() >= 10) days.insert(stem.substr(0, 10));
        }
        auto day = [](int back) {
            const std::tm tm = env::localTime(std::time(nullptr) - static_cast<std::time_t>(back) * 24 * 3600);
            char buf[16];
            std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tm);
            return std::string(buf);
        };
        const int start = days.count(day(0)) ? 0 : 1;
        while (days.count(day(start + streak))) ++streak;
    }
    const std::string sub = "Elo " + std::to_string(player_.rating) + "   " + std::to_string(streak) +
                            (streak == 1 ? tr(" Tag in Folge") : tr(" Tage in Folge"));
    PageFrame pf = pageHeader(tr("Willkommen zurück"), sub);
    const float W = pf.W, x0 = pf.x0, pad = 14 * s, gap = 12 * s;
    float y = pf.y;

    // --- Laufende Partie: ganz oben, ein Tipp und du spielst weiter ------------------------------
    if (gameInProgress() && game_.ply() > 0 && !pick_.active) {
        const float board = 92 * s;
        const float h = pad + board + pad;
        const ImVec2 a(x0, y), b(x0 + W, y + h);
        ImGui::SetCursorScreenPos(a);
        const bool clicked = ImGui::InvisibleButton("##resume", ImVec2(W, h));
        const bool pressed = ImGui::IsItemActive();
        theme_.box(dl, a, b, pressed ? c.surfaceRaised : c.surface, 2.0f);
        dl->AddRectFilled(a, ImVec2(a.x + 5 * s, b.y), Theme::u32(c.accent));  // Akzent-Kante: hier geht es weiter
        drawMiniBoard(dl, game_.position(), ImVec2(a.x + pad, a.y + pad), board);
        const float tx = a.x + pad + board + 14 * s;
        dl->PushClipRect(ImVec2(tx, a.y), ImVec2(b.x - pad, b.y), true);
        dl->AddText(sf, 17 * s, ImVec2(tx, a.y + pad), Theme::u32(c.text), tr("Laufende Partie"));
        std::string who = lanActive() ? std::string(tr("WLAN-Partie")) : bot_ ? tr("gegen ") + playerName(botColor_) : std::string(tr("Zu zweit"));
        who += "  ·  " + std::string(tr("Zug ")) + std::to_string(game_.ply() / 2 + 1);
        dl->AddText(f, 14 * s, ImVec2(tx, a.y + pad + 24 * s), Theme::u32(c.textMuted), who.c_str());
        const bool yourTurn = !bot_ || game_.position().sideToMove() != botColor_;
        dl->AddText(sf, 14.5f * s, ImVec2(tx, a.y + pad + 50 * s), Theme::u32(yourTurn ? c.accent : c.textMuted),
                    (std::string(icon::play) + "  " + (yourTurn ? tr("Du bist am Zug") : tr("Weiterspielen"))).c_str());
        dl->PopClipRect();
        if (clicked) {
            mode_ = Mode::Play;
            playTab_ = 1;
            view_ = -1;
        }
        y += h + gap;
    }

    // --- Spielen ---------------------------------------------------------------------------
    {
        const float h = pad + 30 * s + 3 * 54 * s + 2 * 8 * s + pad;
        theme_.box(dl, ImVec2(x0, y), ImVec2(x0 + W, y + h));
        dl->AddText(sf, 17 * s, ImVec2(x0 + pad, y + pad), Theme::u32(c.text), tr("Spielen"));
        float py = y + pad + 30 * s;
        homePlayButtons(x0 + pad, py, W - 2 * pad, 3 * 54 * s + 2 * 8 * s, 16.5f);
        y += h + gap;
    }

    // --- Karten: Mini-Brett links, Text und Knopf rechts ---------------------------------------
    auto card = [&](int idx, const Position* pos, const Icon& glyph, const std::string& l1, const std::string& l2,
                    const char* button, bool enabled) {
        const float bs = std::min(150 * s, W * 0.40f);
        const float h = bs + 2 * pad;
        theme_.box(dl, ImVec2(x0, y), ImVec2(x0 + W, y + h));
        const ImVec2 b0(x0 + pad, y + pad);
        if (pos)
            drawMiniBoard(dl, *pos, b0, bs);
        else {  // noch nichts da: grosses Symbol statt leerer Flaeche
            theme_.box(dl, b0, ImVec2(b0.x + bs, b0.y + bs), c.surfaceRaised, 1.0f);
            Theme::glyphCentered(dl, theme_.body, 56 * s, ImVec2(b0.x + bs * 0.5f, b0.y + bs * 0.5f),
                                 Theme::u32(c.textMuted), glyph);
        }
        const float tx = b0.x + bs + 14 * s, tw = x0 + W - pad - tx;
        Theme::glyphCentered(dl, theme_.body, 22 * s, ImVec2(tx + 11 * s, b0.y + 11 * s), Theme::u32(c.accent), glyph);
        dl->PushClipRect(ImVec2(tx, y), ImVec2(x0 + W - pad, y + h), true);
        dl->AddText(sf, 15.5f * s, ImVec2(tx, b0.y + 28 * s), Theme::u32(c.text), l1.c_str(), nullptr, tw);
        dl->AddText(f, 14 * s, ImVec2(tx, b0.y + 70 * s), Theme::u32(c.textMuted), l2.c_str(), nullptr, tw);
        dl->PopClipRect();
        ImGui::SetCursorScreenPos(ImVec2(tx, b0.y + bs - 40 * s));
        ImGui::BeginDisabled(!enabled);
        ImGui::PushID(100 + idx);
        const bool clicked = ImGui::Button(tr(button), ImVec2(tw, 40 * s));
        ImGui::PopID();
        ImGui::EndDisabled();
        y += h + gap;
        return clicked;
    };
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
    {
        std::vector<size_t> pool;
        for (size_t i = 0; i < openings().size(); ++i)
            if (openings()[i].moves.size() >= 6) pool.push_back(i);
        const size_t pick = pool[static_cast<size_t>(std::time(nullptr) / (24 * 3600)) % pool.size()];
        const Opening& o = openings()[pick];
        Position pos = Game().position();
        for (const std::string& san : o.moves)
            if (auto m = parseMove(pos, san)) pos.makeMove(*m);
        if (card(1, &pos, icon::book, o.displayName(english()), tr("Eröffnung des Tages"), "Üben", true)) {
            mode_ = Mode::Training;
            trainTab_ = 1;
            startOpeningDrill(pick);
        }
    }

    // --- Letzte Partien (kompakt) --------------------------------------------------------------
    {
        const size_t rows = std::min<size_t>(savedGames_.size(), 6);
        const float rowH = 52 * s;
        const float h = pad + 30 * s + std::max<size_t>(rows, 1) * rowH + pad;
        theme_.box(dl, ImVec2(x0, y), ImVec2(x0 + W, y + h));
        dl->AddText(sf, 17 * s, ImVec2(x0 + pad, y + pad), Theme::u32(c.text), tr("Letzte Partien"));
        float ry = y + pad + 30 * s;
        if (rows == 0)
            dl->AddText(f, 15 * s, ImVec2(x0 + pad, ry + 12 * s), Theme::u32(c.textMuted), tr("Noch keine gespeicherten Partien."));
        for (size_t i = 0; i < rows; ++i) {
            const SavedGame& g = savedGames_[i];
            ImGui::SetCursorScreenPos(ImVec2(x0, ry));
            ImGui::PushID(static_cast<int>(700 + i));
            const bool clicked = ImGui::InvisibleButton("##pg", ImVec2(W, rowH));
            ImGui::PopID();
            const bool youW = g.white == "Du", youB = g.black == "Du";
            ImVec4 tone = c.surfaceRaised;
            if ((youW && g.result == "1-0") || (youB && g.result == "0-1")) tone = c.qBest;
            if ((youW && g.result == "0-1") || (youB && g.result == "1-0")) tone = c.qBlunder;
            const ImVec2 t0(x0 + pad, ry + 9 * s), t1(t0.x + 46 * s, ry + rowH - 9 * s);
            theme_.box(dl, t0, t1, tone, 1.0f);
            const std::string res = g.result == "1/2-1/2" ? "½" : g.result.empty() ? "–" : g.result;
            const ImVec2 rs = hf->CalcTextSizeA(15 * s, FLT_MAX, 0.0f, res.c_str());
            const bool dark = tone.x + tone.y + tone.z < 1.6f;
            dl->AddText(hf, 15 * s, ImVec2((t0.x + t1.x - rs.x) * 0.5f, (t0.y + t1.y - rs.y) * 0.5f),
                        dark ? IM_COL32(255, 255, 255, 255) : Theme::u32(c.text), res.c_str());
            const std::string opp = std::string(tr("gegen ")) + displayPlayer(youW ? g.black : g.white);
            dl->PushClipRect(ImVec2(t1.x + 10 * s, ry), ImVec2(x0 + W - pad, ry + rowH), true);
            dl->AddText(sf, 15 * s, ImVec2(t1.x + 12 * s, ry + 8 * s), Theme::u32(c.text), opp.c_str());
            std::string meta = g.date;
            if (g.accuracyYou) meta += "   " + std::to_string(static_cast<int>(std::lround(*g.accuracyYou))) + " %";
            dl->AddText(f, 13 * s, ImVec2(t1.x + 12 * s, ry + 28 * s), Theme::u32(c.textMuted), meta.c_str());
            dl->PopClipRect();
            if (i + 1 < rows) dl->AddLine(ImVec2(x0 + pad, ry + rowH), ImVec2(x0 + W - pad, ry + rowH), Theme::u32(c.border), 1.0f);
            if (clicked) openSavedGame(g.path);
            ry += rowH;
        }
        y += h + gap;
    }
    pf.y = y;
    pageEnd(pf);
}

}  // namespace chess::ui
