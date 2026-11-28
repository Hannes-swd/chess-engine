// Seite "Statistik": Elo-Verlauf, Bilanz als Ring, Genauigkeit je Partie, Zugqualitaet,
// Ergebnisse je Bot und die eigenen Eroeffnungen. Alles aus profil.json und den gespeicherten Partien.

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "ui/icons.hpp"
#include "core/openings.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace chess::ui {

namespace {

struct Tally {
    int w = 0, d = 0, l = 0;
    int games() const { return w + d + l; }
    double score() const { return games() ? (w + 0.5 * d) / games() * 100.0 : 0.0; }
};

std::string oneDecimal(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", v);
    std::string s = buf;
    if (!english()) std::replace(s.begin(), s.end(), '.', ',');
    return s;
}

constexpr float kPi = 3.14159265f;

}  // namespace

void GuiApp::drawEloCurve(float height, float width) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const auto& h = player_.history;
    if (width <= 0) width = ImGui::GetContentRegionAvail().x;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + width, p0.y + height);
    ImGui::InvisibleButton("##elocurve", ImVec2(width, height));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (h.size() < 2) {
        const char* msg = tr("Die Kurve entsteht mit deinen gewerteten Partien.");
        // Umbrechen, damit der Hinweis auch auf schmalen Bildschirmen im Kasten bleibt
        const float wrap = width - 24 * s;
        const ImVec2 ts = ImGui::CalcTextSize(msg, nullptr, false, wrap);
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p0.x + std::max(12 * s, (width - ts.x) * 0.5f), (p0.y + p1.y - ts.y) * 0.5f),
                    Theme::u32(c.textMuted), msg, nullptr, wrap);
        return;
    }
    int lo = h.front().rating, hi = lo;
    for (const auto& pt : h) lo = std::min(lo, pt.rating), hi = std::max(hi, pt.rating);
    // Raster auf runde Werte (50er), damit die Achse lesbar ist
    lo = (lo - 10) / 50 * 50;
    hi = (hi + 59) / 50 * 50;
    const float padL = 44 * s, pad = 10 * s;
    auto xAt = [&](size_t i) { return p0.x + padL + (width - padL - pad) * static_cast<float>(i) / (h.size() - 1); };
    auto yAt = [&](int r) { return p1.y - pad - (height - 2 * pad) * static_cast<float>(r - lo) / std::max(1, hi - lo); };

    ImFont* f = ImGui::GetFont();
    for (int r = lo; r <= hi; r += 50) {
        const float yy = yAt(r);
        dl->AddLine(ImVec2(p0.x + padL, yy), ImVec2(p1.x - pad, yy), Theme::u32(c.border), 1.0f);
        const std::string t = std::to_string(r);
        dl->AddText(f, 12.5f * s, ImVec2(p0.x, yy - 8 * s), Theme::u32(c.textMuted), t.c_str());
    }

    // Flaeche unter der Kurve, dann die Linie mit eckigen Punkten (gruen = gewonnen, rot = verloren)
    std::vector<ImVec2> line;
    for (size_t i = 0; i < h.size(); ++i) line.emplace_back(xAt(i), yAt(h[i].rating));
    std::vector<ImVec2> area = line;
    area.emplace_back(xAt(h.size() - 1), p1.y - pad);
    area.emplace_back(xAt(0), p1.y - pad);
    dl->AddConcavePolyFilled(area.data(), static_cast<int>(area.size()), Theme::u32(c.accent, 0.22f));
    dl->AddPolyline(line.data(), static_cast<int>(line.size()), Theme::u32(c.ink), ImDrawFlags_None, 2.0f * s);
    for (size_t i = 0; i < line.size(); ++i) {
        const bool up = i > 0 && h[i].rating > h[i - 1].rating;
        const bool down = i > 0 && h[i].rating < h[i - 1].rating;
        const ImVec2 q = line[i];
        const float r = 3.5f * s;
        dl->AddRectFilled(ImVec2(q.x - r, q.y - r), ImVec2(q.x + r, q.y + r), Theme::u32(up ? c.qBest : down ? c.qBlunder : c.surface));
        dl->AddRect(ImVec2(q.x - r, q.y - r), ImVec2(q.x + r, q.y + r), Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
    }

    if (hovered) {
        const float mx = ImGui::GetIO().MousePos.x;
        size_t k = 0;
        for (size_t i = 0; i < h.size(); ++i)
            if (std::abs(xAt(i) - mx) < std::abs(xAt(k) - mx)) k = i;
        dl->AddLine(ImVec2(line[k].x, p0.y + pad), ImVec2(line[k].x, p1.y - pad), Theme::u32(c.ink, 0.5f), 1.0f * s);
        std::string tip = tr("Elo ") + std::to_string(h[k].rating);
        if (!h[k].opponent.empty()) tip += tr("\nGegen ") + displayPlayer(h[k].opponent);
        if (h[k].date.size() >= 10)
            tip += "\n" + h[k].date.substr(8, 2) + "." + h[k].date.substr(5, 2) + "." + h[k].date.substr(0, 4);
        ImGui::SetTooltip("%s", tip.c_str());
    }
}

void GuiApp::pageStats() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    if (ImGui::GetTime() - gamesScannedAt_ > 4.0) scanSavedGames();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    ImFont* f = ImGui::GetFont();

    // --- Daten aus den gespeicherten Partien -------------------------------------------------
    Tally all, asWhite, asBlack;
    std::map<std::string, Tally> byOpponent;
    std::map<std::string, Tally> byOpening;
    std::array<int, kQualityCount> counts{};
    std::vector<double> accuracies;  // aelteste zuerst
    for (auto it = savedGames_.rbegin(); it != savedGames_.rend(); ++it) {  // Liste ist neueste zuerst
        const SavedGame& g = *it;
        const bool white = g.white == "Du", black = g.black == "Du";
        if (!white && !black) continue;
        const int r = g.result == "1-0" ? (white ? 1 : -1) : g.result == "0-1" ? (white ? -1 : 1) : g.result == "1/2-1/2" ? 0 : 2;
        if (r == 2) continue;  // unbeendet
        auto add = [&](Tally& t) { (r > 0 ? t.w : r < 0 ? t.l : t.d)++; };
        add(all);
        add(white ? asWhite : asBlack);
        add(byOpponent[white ? g.black : g.white]);
        if (!g.opening.empty()) add(byOpening[g.opening]);
        for (size_t q = 0; q < counts.size(); ++q) counts[q] += g.countsYou[q];
        if (g.accuracyYou) accuracies.push_back(*g.accuracyYou);
    }
    double accAvg = 0;
    for (double a : accuracies) accAvg += a;
    if (!accuracies.empty()) accAvg /= static_cast<double>(accuracies.size());

    PageFrame pf = pageHeader(tr("Statistik"), tr("Wie du spielst – aus deinen gewerteten und gespeicherten Partien."));
    const float gap = 16 * s, pad = 16 * s;
    float y = pf.y;

    // --- Kennzahlen ---------------------------------------------------------------------
    {
        const float th = 92 * s;
        const int tcols = narrow_ ? 2 : 5;  // Handy: zwei Kacheln pro Zeile
        const float tw = (pf.W - (tcols - 1) * 10 * s) / tcols;
        const std::string vals[5] = {std::to_string(player_.rating), std::to_string(player_.peak), std::to_string(player_.games),
                                     all.games() ? std::to_string(static_cast<int>(std::lround(all.score()))) + " %" : "–",
                                     accuracies.empty() ? "–" : oneDecimal(accAvg)};
        const char* labels[5] = {"Elo", tr("Bestwert"), tr("gewertete Partien"), tr("Punkte aus allen Partien"),
                                 tr("Genauigkeit im Schnitt")};
        for (int i = 0; i < 5; ++i) {
            const ImVec2 a(pf.x0 + (i % tcols) * (tw + 10 * s), y + (i / tcols) * (th + 10 * s));
            statTile(dl, a, ImVec2(a.x + tw, a.y + th), vals[i], labels[i], i == 0 ? c.accent : c.text);
        }
        y += ((5 + tcols - 1) / tcols) * (th + 10 * s) - 10 * s + gap;
    }

    // --- Elo-Verlauf | Bilanz-Ring -------------------------------------------------------------
    {
        const float h = 300 * s;
        const float rightW = narrow_ ? pf.W : std::clamp(pf.W * 0.30f, 280 * s, 360 * s);
        const float leftW = narrow_ ? pf.W : pf.W - rightW - gap;
        theme_.box(dl, ImVec2(pf.x0, y), ImVec2(pf.x0 + leftW, y + h));
        dl->AddText(sf, 16 * s, ImVec2(pf.x0 + pad, y + pad), Theme::u32(c.text), tr("Elo-Verlauf"));
        ImGui::SetCursorScreenPos(ImVec2(pf.x0 + pad, y + pad + 32 * s));
        drawEloCurve(h - 2 * pad - 32 * s, leftW - 2 * pad);

        if (narrow_) y += h + gap;  // Handy: Ring unter die Kurve
        const float rx = narrow_ ? pf.x0 : pf.x0 + leftW + gap;
        theme_.box(dl, ImVec2(rx, y), ImVec2(rx + rightW, y + h));
        dl->AddText(sf, 16 * s, ImVec2(rx + pad, y + pad), Theme::u32(c.text), tr("Bilanz"));
        const ImVec2 ctr(rx + rightW * 0.5f, y + pad + 34 * s + 86 * s);
        const float r = 74 * s, thick = 26 * s;
        if (all.games() == 0) {
            dl->AddCircle(ctr, r, Theme::u32(c.border), 64, thick);
        } else {
            const float parts[3] = {static_cast<float>(all.w), static_cast<float>(all.d), static_cast<float>(all.l)};
            const ImVec4 cols[3] = {c.qBest, c.textMuted, c.qBlunder};
            float a0 = -kPi * 0.5f;
            for (int i = 0; i < 3; ++i) {
                if (parts[i] <= 0) continue;
                const float a1 = a0 + 2 * kPi * parts[i] / all.games();
                dl->PathArcTo(ctr, r, a0, a1, 48);
                dl->PathStroke(Theme::u32(cols[i]), ImDrawFlags_None, thick);
                a0 = a1;
            }
        }
        dl->AddCircle(ctr, r + thick * 0.5f, Theme::u32(c.ink), 64, 1.5f * s);
        dl->AddCircle(ctr, r - thick * 0.5f, Theme::u32(c.ink), 64, 1.5f * s);
        const std::string pct = all.games() ? std::to_string(static_cast<int>(std::lround(all.score()))) + "%" : "–";
        const ImVec2 ps = hf->CalcTextSizeA(30 * s, FLT_MAX, 0.0f, pct.c_str());
        dl->AddText(hf, 30 * s, ImVec2(ctr.x - ps.x * 0.5f, ctr.y - ps.y * 0.6f), Theme::u32(c.text), pct.c_str());
        const char* ptsLabel = tr("Punkte");
        const ImVec2 ls = f->CalcTextSizeA(13 * s, FLT_MAX, 0.0f, ptsLabel);
        dl->AddText(f, 13 * s, ImVec2(ctr.x - ls.x * 0.5f, ctr.y + ps.y * 0.4f), Theme::u32(c.textMuted), ptsLabel);
        // Legende
        const char* names[3] = {tr("Siege"), tr("Remis"), tr("Niederlagen")};
        const int vals[3] = {all.w, all.d, all.l};
        const ImVec4 cols[3] = {c.qBest, c.textMuted, c.qBlunder};
        const float ly = y + h - pad - 22 * s;
        const float lw = (rightW - 2 * pad) / 3;
        for (int i = 0; i < 3; ++i) {
            const float lx = rx + pad + i * lw;
            dl->AddRectFilled(ImVec2(lx, ly + 4 * s), ImVec2(lx + 12 * s, ly + 16 * s), Theme::u32(cols[i]));
            dl->AddRect(ImVec2(lx, ly + 4 * s), ImVec2(lx + 12 * s, ly + 16 * s), Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
            const std::string t = std::to_string(vals[i]) + " " + names[i];
            dl->AddText(f, 13.5f * s, ImVec2(lx + 18 * s, ly + 1 * s), Theme::u32(c.text), t.c_str());
        }
        y += h + gap;
    }

    // --- Genauigkeit je Partie | Zugqualitaet ------------------------------------------------------
    {
        const float h = 290 * s;
        const float leftW = narrow_ ? pf.W : (pf.W - gap) * 0.58f;
        const float rightW = narrow_ ? pf.W : pf.W - gap - leftW;
        theme_.box(dl, ImVec2(pf.x0, y), ImVec2(pf.x0 + leftW, y + h));
        dl->AddText(sf, 16 * s, ImVec2(pf.x0 + pad, y + pad), Theme::u32(c.text), tr("Genauigkeit je Partie"));
        if (accuracies.empty()) {
            dl->AddText(f, 15 * s, ImVec2(pf.x0 + pad, y + pad + 40 * s), Theme::u32(c.textMuted),
                        tr("Noch keine analysierte Partie. Nach jeder Partie wird automatisch analysiert."));
        } else {
            const size_t n = std::min<size_t>(accuracies.size(), 30);
            const size_t first = accuracies.size() - n;
            const float gx = pf.x0 + pad + 30 * s, gy0 = y + pad + 34 * s, gy1 = y + h - pad - 4 * s;
            const float gw = leftW - 2 * pad - 30 * s;
            auto yAt = [&](double v) { return gy1 - (gy1 - gy0) * static_cast<float>(std::clamp(v, 0.0, 100.0) / 100.0); };
            for (int v = 0; v <= 100; v += 25) {
                dl->AddLine(ImVec2(gx, yAt(v)), ImVec2(gx + gw, yAt(v)), Theme::u32(c.border), 1.0f);
                dl->AddText(f, 12 * s, ImVec2(pf.x0 + pad, yAt(v) - 8 * s), Theme::u32(c.textMuted), std::to_string(v).c_str());
            }
            const float slot = gw / static_cast<float>(n);
            const float bw = std::min(slot * 0.7f, 28 * s);
            for (size_t i = 0; i < n; ++i) {
                const double v = accuracies[first + i];
                const float x = gx + slot * (i + 0.5f) - bw * 0.5f;
                const ImVec4 col = v >= 85 ? c.qBest : v >= 70 ? c.qInaccuracy : c.qMistake;
                const ImVec2 a(x, yAt(v)), b(x + bw, gy1);
                dl->AddRectFilled(a, b, Theme::u32(col));
                dl->AddRect(a, b, Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
                if (ImGui::IsMouseHoveringRect(ImVec2(x, gy0), b))
                    ImGui::SetTooltip("%s %s %%", tr("Genauigkeit"), oneDecimal(v).c_str());
            }
            // Schnitt als gestrichelte Linie mit gelbem Etikett
            const float ay = yAt(accAvg);
            for (float x = gx; x < gx + gw; x += 12 * s)
                dl->AddLine(ImVec2(x, ay), ImVec2(std::min(x + 6 * s, gx + gw), ay), Theme::u32(c.ink), 1.5f * s);
            const std::string avgT = tr("Schnitt ") + oneDecimal(accAvg);
            const ImVec2 at = f->CalcTextSizeA(13 * s, FLT_MAX, 0.0f, avgT.c_str());
            const ImVec2 l0(gx + gw - at.x - 10 * s, ay - at.y - 8 * s), l1(gx + gw, ay - 2 * s);
            theme_.box(dl, l0, l1, c.highlight, 1.0f);
            dl->AddText(f, 13 * s, ImVec2(l0.x + 5 * s, l0.y + 3 * s), Theme::u32(c.highlightText), avgT.c_str());
        }

        if (narrow_) y += h + gap;
        const float rx = narrow_ ? pf.x0 : pf.x0 + leftW + gap;
        theme_.box(dl, ImVec2(rx, y), ImVec2(rx + rightW, y + h));
        dl->AddText(sf, 16 * s, ImVec2(rx + pad, y + pad), Theme::u32(c.text), tr("Deine Züge nach Qualität"));
        const MoveQuality order[] = {MoveQuality::Brilliant, MoveQuality::Great,      MoveQuality::Best,    MoveQuality::Excellent,
                                     MoveQuality::Good,      MoveQuality::Inaccuracy, MoveQuality::Mistake, MoveQuality::Miss,
                                     MoveQuality::Blunder};
        int maxN = 1;
        for (MoveQuality q : order) maxN = std::max(maxN, counts[static_cast<size_t>(q)]);
        const float rowH = (h - 2 * pad - 34 * s) / 9;
        const float labelW = 150 * s;
        for (size_t i = 0; i < std::size(order); ++i) {
            const MoveQuality q = order[i];
            const int n = counts[static_cast<size_t>(q)];
            const float ry = y + pad + 34 * s + i * rowH;
            theme_.qualityBadge(dl, q, ImVec2(rx + pad + 9 * s, ry + rowH * 0.5f), 9 * s);
            dl->AddText(f, 14 * s, ImVec2(rx + pad + 26 * s, ry + rowH * 0.5f - 8 * s), Theme::u32(c.text), tr(qualityName(q)).c_str());
            const float bx = rx + pad + labelW, bwMax = rightW - 2 * pad - labelW - 40 * s;
            const float bw = bwMax * static_cast<float>(n) / static_cast<float>(maxN);
            if (n > 0) {
                dl->AddRectFilled(ImVec2(bx, ry + rowH * 0.25f), ImVec2(bx + bw, ry + rowH * 0.75f), Theme::u32(theme_.quality(q)));
                dl->AddRect(ImVec2(bx, ry + rowH * 0.25f), ImVec2(bx + bw, ry + rowH * 0.75f), Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
            }
            dl->AddText(f, 13.5f * s, ImVec2(bx + bw + 8 * s, ry + rowH * 0.5f - 8 * s), Theme::u32(c.textMuted),
                        std::to_string(n).c_str());
        }
        y += h + gap;
    }

    // --- Fehler-Karte, Phasen, Tageszeit, Eroeffnungsbaum (viz.cpp) -------------------------------
    y = statsVisuals(pf.x0, pf.W, y);

    // --- Gegen die Bots | Eroeffnungen | Weiss/Schwarz -------------------------------------------
    {
        const float colW = narrow_ ? pf.W : (pf.W - 2 * gap) / 3;
        auto bars = [&](float x, float top, const char* title, const std::vector<std::pair<std::string, Tally>>& rows,
                        float h) {
            theme_.box(dl, ImVec2(x, top), ImVec2(x + colW, top + h));
            dl->AddText(sf, 16 * s, ImVec2(x + pad, top + pad), Theme::u32(c.text), title);
            float ry = top + pad + 36 * s;
            if (rows.empty()) dl->AddText(f, 14.5f * s, ImVec2(x + pad, ry), Theme::u32(c.textMuted), tr("Noch keine Daten."));
            for (const auto& [name, t] : rows) {
                const float fullW = colW - 2 * pad;
                const std::string nums = std::to_string(t.w) + "-" + std::to_string(t.d) + "-" + std::to_string(t.l);
                const float nw = f->CalcTextSizeA(13.5f * s, FLT_MAX, 0.0f, nums.c_str()).x;
                dl->PushClipRect(ImVec2(x + pad, ry), ImVec2(x + pad + fullW - nw - 10 * s, ry + 20 * s), true);
                dl->AddText(f, 14.5f * s, ImVec2(x + pad, ry), Theme::u32(c.text), name.c_str());
                dl->PopClipRect();
                dl->AddText(f, 13.5f * s, ImVec2(x + pad + fullW - nw, ry + 1 * s), Theme::u32(c.textMuted), nums.c_str());
                const float by = ry + 22 * s;
                const float total = static_cast<float>(std::max(1, t.games()));
                float bx = x + pad;
                const float parts[3] = {t.w / total, t.d / total, t.l / total};
                const ImVec4 cols[3] = {c.qBest, c.textMuted, c.qBlunder};
                for (int i = 0; i < 3; ++i) {
                    const float ww = fullW * parts[i];
                    if (ww > 0) dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + ww, by + 10 * s), Theme::u32(cols[i]));
                    bx += ww;
                }
                dl->AddRect(ImVec2(x + pad, by), ImVec2(x + pad + fullW, by + 10 * s), Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
                ry += 46 * s;
            }
        };
        std::vector<std::pair<std::string, Tally>> opp;
        for (const auto& [name, t] : byOpponent) opp.emplace_back(displayPlayer(name), t);
        std::sort(opp.begin(), opp.end(), [](const auto& a, const auto& b) { return a.second.games() > b.second.games(); });
        if (opp.size() > 8) opp.resize(8);
        std::vector<std::pair<std::string, Tally>> ops;
        for (const auto& [name, t] : byOpening) ops.emplace_back(localizedOpeningName(name, english()), t);
        std::sort(ops.begin(), ops.end(), [](const auto& a, const auto& b) { return a.second.games() > b.second.games(); });
        if (ops.size() > 8) ops.resize(8);
        std::vector<std::pair<std::string, Tally>> colors;
        if (asWhite.games()) colors.emplace_back(tr("Mit Weiß"), asWhite);
        if (asBlack.games()) colors.emplace_back(tr("Mit Schwarz"), asBlack);
        // Nebeneinander gleich hoch; auf dem Handy untereinander, jeder Kasten so hoch wie sein Inhalt
        const size_t rowsMax = std::max<size_t>({opp.size(), ops.size(), colors.size(), 2});
        auto heightFor = [&](size_t rows) { return pad + 36 * s + (narrow_ ? std::max<size_t>(rows, 1) : rowsMax) * 46 * s + pad; };
        bars(pf.x0, y, tr("Gegen die Bots"), opp, heightFor(opp.size()));
        if (narrow_) y += heightFor(opp.size()) + gap;
        bars(narrow_ ? pf.x0 : pf.x0 + colW + gap, y, tr("Deine Eröffnungen"), ops, heightFor(ops.size()));
        if (narrow_) y += heightFor(ops.size()) + gap;
        bars(narrow_ ? pf.x0 : pf.x0 + 2 * (colW + gap), y, tr("Mit Weiß und Schwarz"), colors, heightFor(colors.size()));
        y += heightFor(colors.size()) + gap;
    }
    pf.y = y;
    pageEnd(pf);
}

}  // namespace chess::ui
