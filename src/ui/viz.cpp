// Grafiken: Zug-Streifen, Material- und Bedenkzeit-Verlauf (Analyse), Fehler-Karte, Phasen,
// Tageszeit-Raster und Eroeffnungsbaum (Statistik), Trainingsverlauf, Bedrohungs-Pfeile.

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "app/environment.hpp"
#include "core/openings.hpp"
#include "ui/icons.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <fstream>
#include <functional>
#include <sstream>

namespace chess::ui {

namespace {

ImVec4 mix(const ImVec4& a, const ImVec4& b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

std::string readText(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string secondsText(int ms) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), ms < 10000 ? "%.1f s" : "%.0f s", ms / 1000.0);
    std::string s = buf;
    if (!english()) std::replace(s.begin(), s.end(), '.', ',');
    return s;
}

// Materialbilanz (Weiss minus Schwarz, Centipawns, ohne Koenige)
int materialBalance(const Position& pos) {
    int sum = 0;
    for (Square sq = 0; sq < pos.squareCount(); ++sq) {
        const Piece& pc = pos.at(sq);
        if (pc.empty()) continue;
        const PieceType& t = pos.registry().shown(pc.type);
        if (t.royal) continue;
        sum += pc.color == Color::White ? t.value : -t.value;
    }
    return sum;
}

int nonPawnMaterial(const Position& pos) {
    int sum = 0;
    for (Square sq = 0; sq < pos.squareCount(); ++sq) {
        const Piece& pc = pos.at(sq);
        if (pc.empty()) continue;
        const PieceType& t = pos.registry().shown(pc.type);
        if (!t.royal && !t.pawnLike) sum += t.value;
    }
    return sum;
}

}  // namespace

// Farbe fuer ein Ergebnis 0..1 (rot ueber gelb nach gruen)
ImVec4 GuiApp::scoreColor(double score) const {
    const Palette& c = theme_.p();
    const float t = static_cast<float>(score);
    return t < 0.5f ? mix(c.qBlunder, c.qInaccuracy, t * 2) : mix(c.qInaccuracy, c.qBest, (t - 0.5f) * 2);
}

// ===========================================================================
// Analyse: Zug-Streifen, Material, Bedenkzeit
// ===========================================================================

void GuiApp::drawMoveStrip(float height) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    if (!analysis_) return;
    const GameAnalysis& a = *analysis_;
    const int points = static_cast<int>(a.whiteEvals.size());
    if (points < 2) return;
    const float width = ImGui::GetContentRegionAvail().x;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##strip", ImVec2(width, height + 8 * s));  // darunter: Marken fuer wichtige Momente
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto xAt = [&](int k) { return p0.x + width * k / static_cast<float>(points - 1); };
    const int current = viewPly() - 1;
    for (const MoveReview& r : a.moves) {
        const int k = r.ply;
        if (k + 1 >= points) continue;
        const ImVec2 b0(xAt(k), p0.y), b1(xAt(k + 1), p0.y + height);
        dl->AddRectFilled(b0, b1, Theme::u32(theme_.quality(r.quality)));
        if (b1.x - b0.x > 5 * s) dl->AddLine(ImVec2(b1.x, b0.y), ImVec2(b1.x, b1.y), Theme::u32(c.ink, 0.35f), 1.0f);
        if (k == current) dl->AddRect(ImVec2(b0.x - 1, b0.y - 2 * s), ImVec2(b1.x + 1, b1.y + 2 * s), Theme::u32(c.ink), 0.0f, 0, 2.0f * s);
        if (hovered && ImGui::IsMouseHoveringRect(b0, b1)) {
            ImGui::SetTooltip("%s   %s", figurine(moveLabel(k)).c_str(), tr(qualityName(r.quality)).c_str());
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                preview_.reset();
                setView(k + 1);
            }
        }
    }
    dl->AddRect(p0, ImVec2(p0.x + width, p0.y + height), Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
    // Wichtige Momente (Halt im Zeitraffer): kleine Dreiecke unter dem Streifen
    for (int k : keyMoments()) {
        if (k < 1 || k >= points) continue;
        const float x = (xAt(k - 1) + xAt(k)) * 0.5f;
        const float y = p0.y + height + 1.5f * s;
        dl->AddTriangleFilled(ImVec2(x, y), ImVec2(x - 4.5f * s, y + 6.5f * s), ImVec2(x + 4.5f * s, y + 6.5f * s),
                              Theme::u32(k == viewPly() ? c.accent : c.ink));
    }
}

const std::vector<int>& GuiApp::materialHistory() {
    if (materialGen_ != generation_ || materialPly_ != game_.ply()) {
        materialGen_ = generation_;
        materialPly_ = game_.ply();
        materialDiff_.clear();
        for (int k = 0; k <= game_.ply(); ++k) materialDiff_.push_back(materialBalance(game_.positionAt(k)));
    }
    return materialDiff_;
}

void GuiApp::drawMaterialCurve(float height) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const std::vector<int>& m = materialHistory();
    const int points = static_cast<int>(m.size());
    if (points < 2) return;
    const float width = ImGui::GetContentRegionAvail().x;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##material", ImVec2(width, height));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    int maxAbs = 300;
    for (int v : m) maxAbs = std::max(maxAbs, std::abs(v));
    const float mid = p0.y + height * 0.5f;
    auto xAt = [&](int k) { return p0.x + width * k / static_cast<float>(points - 1); };
    auto yAt = [&](int v) { return mid - (height * 0.5f - 3 * s) * static_cast<float>(v) / maxAbs; };
    dl->AddRectFilled(p0, ImVec2(p0.x + width, p0.y + height), Theme::u32(c.surface));
    // Treppe: Material aendert sich sprunghaft
    for (int k = 0; k + 1 < points; ++k) {
        const int v = m[static_cast<size_t>(k + 1)];
        if (v == 0) continue;
        const ImVec2 a(xAt(k), std::min(mid, yAt(v))), b(xAt(k + 1), std::max(mid, yAt(v)));
        dl->AddRectFilled(a, b, Theme::u32(v > 0 ? c.whiteFill : c.blackFill));
    }
    dl->AddLine(ImVec2(p0.x, mid), ImVec2(p0.x + width, mid), Theme::u32(c.ink, 0.5f), 1.0f);
    const int current = std::clamp(viewPly(), 0, points - 1);
    dl->AddLine(ImVec2(xAt(current), p0.y), ImVec2(xAt(current), p0.y + height), Theme::u32(c.accent), 2.0f * s);
    dl->AddRect(p0, ImVec2(p0.x + width, p0.y + height), Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
    if (hovered) {
        const float mx = ImGui::GetIO().MousePos.x;
        const int k = std::clamp(static_cast<int>(std::lround((mx - p0.x) / width * (points - 1))), 0, points - 1);
        const int v = m[static_cast<size_t>(k)];
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%s%.1f", v > 0 ? "+" : "", v / 100.0);
        std::string val = buf;
        if (!english()) std::replace(val.begin(), val.end(), '.', ',');
        const std::string who = v == 0 ? std::string(tr("Material gleich"))
                                       : (v > 0 ? std::string(tr("Weiß")) : std::string(tr("Schwarz"))) + " " + val;
        ImGui::SetTooltip("%s\n%s", k == 0 ? tr("Startstellung") : figurine(moveLabel(k - 1)).c_str(), who.c_str());
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            preview_.reset();
            setView(k);
        }
    }
}

bool GuiApp::hasThinkTimes() const {
    for (int ms : thinkMs_)
        if (ms >= 0) return true;
    return false;
}

void GuiApp::drawThinkTimes(float height) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const int n = game_.ply();
    if (n < 1 || !hasThinkTimes()) return;
    const float width = ImGui::GetContentRegionAvail().x;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##think", ImVec2(width, height));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    int maxMs = 1000;
    for (int ms : thinkMs_) maxMs = std::max(maxMs, ms);
    const float slot = width / static_cast<float>(n);
    dl->AddRectFilled(p0, ImVec2(p0.x + width, p0.y + height), Theme::u32(c.surface));
    const Position& start = game_.startPosition();
    for (int k = 0; k < n && k < static_cast<int>(thinkMs_.size()); ++k) {
        const int ms = thinkMs_[static_cast<size_t>(k)];
        if (ms < 0) continue;
        const Color mover = (k % 2 == 0) ? start.sideToMove() : opposite(start.sideToMove());
        // Wurzel-Skala: kurze Zeiten bleiben sichtbar, lange sprengen nicht alles
        const float h = (height - 3 * s) * std::sqrt(static_cast<float>(ms) / maxMs);
        const ImVec2 a(p0.x + slot * k + slot * 0.12f, p0.y + height - h), b(p0.x + slot * (k + 1) - slot * 0.12f, p0.y + height);
        ImVec4 fill = mover == Color::White ? c.whiteFill : c.blackFill;
        if (const MoveReview* r = reviewFor(k); r && isError(r->quality)) fill = theme_.quality(r->quality);
        dl->AddRectFilled(a, b, Theme::u32(fill));
        if (slot > 5 * s) dl->AddRect(a, b, Theme::u32(c.ink, 0.7f), 0.0f, 0, 1.0f);
        if (ImGui::IsMouseHoveringRect(ImVec2(a.x, p0.y), b)) {
            ImGui::SetTooltip("%s   %s", figurine(moveLabel(k)).c_str(), secondsText(ms).c_str());
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                preview_.reset();
                setView(k + 1);
            }
        }
    }
    dl->AddRect(p0, ImVec2(p0.x + width, p0.y + height), Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
}

// ===========================================================================
// Statistik: Auswertung je gespeicherter Partie (einmal je Datei berechnet)
// ===========================================================================

const GuiApp::GameFacts& GuiApp::gameFacts(const SavedGame& g) {
    const std::string key = g.path.string();
    if (auto it = factsCache_.find(key); it != factsCache_.end()) return it->second;
    GameFacts f;
    f.youWhite = g.white == "Du";
    f.youPlay = f.youWhite || g.black == "Du";
    if (g.result == "1-0") f.score = f.youWhite ? 1.0 : 0.0;
    if (g.result == "0-1") f.score = f.youWhite ? 0.0 : 1.0;
    if (g.result == "1/2-1/2") f.score = 0.5;
    if (!f.youPlay) f.score = -1;
    const std::string stem = g.path.stem().string();
    if (stem.size() >= 15 && stem[4] == '-' && stem[10] == '_') {
        std::tm tm{};
        tm.tm_year = std::atoi(stem.substr(0, 4).c_str()) - 1900;
        tm.tm_mon = std::atoi(stem.substr(5, 2).c_str()) - 1;
        tm.tm_mday = std::atoi(stem.substr(8, 2).c_str());
        tm.tm_hour = 12;
        std::mktime(&tm);
        f.weekday = (tm.tm_wday + 6) % 7;  // Montag = 0
        f.hour = std::atoi(stem.substr(11, 2).c_str());
    }
    if (const auto rec = parsePgn(readText(g.path))) {
        f.san.reserve(rec->moves.size());
        for (const std::string& m : rec->moves) f.san.push_back(plainSan(m));
        f.standardStart = rec->tag("FEN").empty();
        const std::vector<PlyFact> facts = plyFactsFromComments(*rec);
        const Color you = f.youWhite ? Color::White : Color::Black;
        try {
            const Game game = gameFromPgn(*rec);
            const bool std8 = game.position().width() == 8 && game.position().height() == 8;
            for (size_t i = 0; i < facts.size() && static_cast<int>(i) < game.ply(); ++i) {
                const PlyFact& pf = facts[i];
                if (!f.youPlay || pf.mover != you) continue;
                const Position& before = game.positionAt(static_cast<int>(i));
                const int phase = nonPawnMaterial(before) <= 2600 ? 2 : i < 20 ? 0 : 1;
                if (pf.accuracy) {
                    f.phaseSum[phase] += *pf.accuracy;
                    ++f.phaseN[phase];
                }
                if (std8 && pf.quality >= 0 && isError(static_cast<MoveQuality>(pf.quality))) {
                    const Move& mv = game.moves()[i];
                    f.errorSquares.push_back(before.fileOf(mv.to) + 8 * before.rankOf(mv.to));
                }
            }
        } catch (const std::exception&) {
        }
    }
    return factsCache_.emplace(key, std::move(f)).first->second;
}

float GuiApp::statsVisuals(float x0, float W, float y) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const float gap = 16 * s, pad = 16 * s;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    ImFont* f = ImGui::GetFont();

    // Daten sammeln
    std::array<int, 64> errors{};
    double phaseSum[3] = {}, phaseN[3] = {};
    int todN[7][8] = {};
    double todPts[7][8] = {};
    for (const SavedGame& g : savedGames_) {
        const GameFacts& gf = gameFacts(g);
        if (!gf.youPlay) continue;
        for (int sq : gf.errorSquares)
            if (sq >= 0 && sq < 64) ++errors[static_cast<size_t>(sq)];
        for (int p = 0; p < 3; ++p) phaseSum[p] += gf.phaseSum[p], phaseN[p] += gf.phaseN[p];
        if (gf.weekday >= 0 && gf.hour >= 0 && gf.score >= 0) {
            ++todN[gf.weekday][gf.hour / 3];
            todPts[gf.weekday][gf.hour / 3] += gf.score;
        }
    }

    // --- Reihe: Fehler-Karte | Phasen | Tageszeit ------------------------------------------------
    const float h = 400 * s;
    // Handy: die drei Kaesten stehen untereinander und sind nur so hoch wie ihr Inhalt
    const float h2 = narrow_ ? 336 * s : h, h3 = narrow_ ? 340 * s : h;
    const float w1 = narrow_ ? W : h;  // quadratisch (Handy: volle Breite, alles untereinander)
    const float w3 = narrow_ ? W : std::clamp((W - w1 - 2 * gap) * 0.55f, 320 * s, 520 * s);
    const float w2 = narrow_ ? W : W - w1 - w3 - 2 * gap;
    {
        const ImVec2 a(x0, y), b(x0 + w1, y + h);
        theme_.box(dl, a, b);
        dl->AddText(sf, 16 * s, ImVec2(a.x + pad, a.y + pad), Theme::u32(c.text), tr("Wo deine Fehler passieren"));
        const float board = std::min(w1 - 2 * pad - 18 * s, h - pad - 34 * s - pad - 20 * s);  // Platz fuer a-h darunter
        const ImVec2 o(a.x + pad + 18 * s, a.y + pad + 34 * s);
        const float cell = std::floor(board / 8);
        int maxE = 1;
        for (int n : errors) maxE = std::max(maxE, n);
        for (int ry = 0; ry < 8; ++ry)
            for (int fx = 0; fx < 8; ++fx) {
                const int n = errors[static_cast<size_t>(fx + 8 * ry)];
                const ImVec2 q0(o.x + fx * cell, o.y + (7 - ry) * cell), q1(q0.x + cell, q0.y + cell);
                const bool light = (fx + ry) % 2 == 1;
                dl->AddRectFilled(q0, q1, Theme::u32(light ? c.boardLight : c.boardDark, 0.45f));
                if (n > 0) {
                    dl->AddRectFilled(q0, q1, Theme::u32(c.qBlunder, 0.18f + 0.72f * n / maxE));
                    const std::string t = std::to_string(n);
                    const ImVec2 ts = hf->CalcTextSizeA(15 * s, FLT_MAX, 0.0f, t.c_str());
                    dl->AddText(hf, 15 * s, ImVec2(q0.x + (cell - ts.x) * 0.5f, q0.y + (cell - ts.y) * 0.5f),
                                IM_COL32(255, 255, 255, 255), t.c_str());
                }
                if (ImGui::IsMouseHoveringRect(q0, q1)) {
                    const char sq[3] = {static_cast<char>('a' + fx), static_cast<char>('1' + ry), 0};
                    ImGui::SetTooltip(tr("%s: %d Fehler mit Ziel auf diesem Feld"), sq, n);
                }
            }
        dl->AddRect(o, ImVec2(o.x + 8 * cell, o.y + 8 * cell), Theme::u32(c.ink), 0.0f, 0, 1.5f * s);
        for (int i = 0; i < 8; ++i) {
            const char file[2] = {static_cast<char>('a' + i), 0}, rank[2] = {static_cast<char>('8' - i), 0};
            dl->AddText(f, 12 * s, ImVec2(o.x + i * cell + cell * 0.42f, o.y + 8 * cell + 2 * s), Theme::u32(c.textMuted), file);
            dl->AddText(f, 12 * s, ImVec2(o.x - 14 * s, o.y + i * cell + cell * 0.36f), Theme::u32(c.textMuted), rank);
        }
    }
    {
        const ImVec2 a(narrow_ ? x0 : x0 + w1 + gap, narrow_ ? y + h + gap : y), b(a.x + w2, a.y + h2);
        theme_.box(dl, a, b);
        dl->AddText(sf, 16 * s, ImVec2(a.x + pad, a.y + pad), Theme::u32(c.text), tr("Genauigkeit nach Phase"));
        const char* names[3] = {tr("Eröffnung"), tr("Mittelspiel"), tr("Endspiel")};
        const float rowH = (h2 - pad * 2 - 40 * s) / 3;
        int worst = -1;
        double worstV = 101;
        for (int p = 0; p < 3; ++p)
            if (phaseN[p] > 0 && phaseSum[p] / phaseN[p] < worstV) worstV = phaseSum[p] / phaseN[p], worst = p;
        for (int p = 0; p < 3; ++p) {
            const float ry = a.y + pad + 40 * s + p * rowH;
            dl->AddText(sf, 15 * s, ImVec2(a.x + pad, ry), Theme::u32(c.text), names[p]);
            const std::string cnt = phaseN[p] > 0 ? std::to_string(static_cast<int>(phaseN[p])) + tr(" Züge") : tr("keine Daten");
            const float cw = f->CalcTextSizeA(13 * s, FLT_MAX, 0.0f, cnt.c_str()).x;
            dl->AddText(f, 13 * s, ImVec2(b.x - pad - cw, ry + 1 * s), Theme::u32(c.textMuted), cnt.c_str());
            const ImVec2 m0(a.x + pad, ry + 26 * s), m1(b.x - pad - 64 * s, ry + 48 * s);
            dl->AddRectFilled(m0, m1, Theme::u32(c.bg));
            if (phaseN[p] > 0) {
                const double v = phaseSum[p] / phaseN[p];
                dl->AddRectFilled(m0, ImVec2(m0.x + (m1.x - m0.x) * static_cast<float>(v / 100.0), m1.y),
                                  Theme::u32(v >= 85 ? c.qBest : v >= 70 ? c.qInaccuracy : c.qMistake));
                const std::string t = std::to_string(static_cast<int>(std::lround(v))) + "%";
                dl->AddText(hf, 20 * s, ImVec2(m1.x + 10 * s, m0.y - 1 * s), Theme::u32(c.text), t.c_str());
            }
            dl->AddRect(m0, m1, Theme::u32(c.ink), 0.0f, 0, 1.5f * s);
            if (p == worst && phaseN[0] + phaseN[1] + phaseN[2] > 0) {
                const char* t = tr("hier verlierst du am meisten");
                dl->AddText(f, 12.5f * s, ImVec2(a.x + pad, m1.y + 5 * s), Theme::u32(c.qMistake), t);
            }
        }
    }
    {
        const ImVec2 a(narrow_ ? x0 : x0 + w1 + gap + w2 + gap, narrow_ ? y + h + gap + h2 + gap : y), b(a.x + w3, a.y + h3);
        theme_.box(dl, a, b);
        dl->AddText(sf, 16 * s, ImVec2(a.x + pad, a.y + pad), Theme::u32(c.text), tr("Wann du spielst und wie gut"));
        const char* days[7] = {tr("Mo"), tr("Di"), tr("Mi"), tr("Do"), tr("Fr"), tr("Sa"), tr("So")};
        const float labelW = 30 * s;
        const float gx = a.x + pad + labelW, gy = a.y + pad + 58 * s;
        const float cw = (w3 - 2 * pad - labelW) / 8, ch = (h3 - pad - 58 * s - pad - 30 * s) / 7;
        for (int col = 0; col < 8; ++col) {
            const std::string t = std::to_string(col * 3);
            dl->AddText(f, 12 * s, ImVec2(gx + col * cw + 3 * s, gy - 18 * s), Theme::u32(c.textMuted), t.c_str());
        }
        for (int d = 0; d < 7; ++d) {
            dl->AddText(f, 12.5f * s, ImVec2(a.x + pad, gy + d * ch + ch * 0.5f - 8 * s), Theme::u32(c.textMuted), days[d]);
            for (int col = 0; col < 8; ++col) {
                const ImVec2 q0(gx + col * cw + 2 * s, gy + d * ch + 2 * s), q1(gx + (col + 1) * cw - 2 * s, gy + (d + 1) * ch - 2 * s);
                const int n = todN[d][col];
                dl->AddRectFilled(q0, q1, Theme::u32(n ? scoreColor(todPts[d][col] / n) : c.bg));
                dl->AddRect(q0, q1, Theme::u32(c.ink, n ? 0.9f : 0.2f), 0.0f, 0, 1.0f * s);
                if (n) {
                    const std::string t = std::to_string(n);
                    const ImVec2 ts = f->CalcTextSizeA(13 * s, FLT_MAX, 0.0f, t.c_str());
                    dl->AddText(f, 13 * s, ImVec2((q0.x + q1.x - ts.x) * 0.5f, (q0.y + q1.y - ts.y) * 0.5f),
                                IM_COL32(255, 255, 255, 255), t.c_str());
                }
                if (ImGui::IsMouseHoveringRect(q0, q1)) {
                    if (n)
                        ImGui::SetTooltip(tr("%s %d–%d Uhr: %d Partien, %d %% Punkte"), days[d], col * 3, col * 3 + 3, n,
                                          static_cast<int>(std::lround(todPts[d][col] / n * 100)));
                    else
                        ImGui::SetTooltip(tr("%s %d–%d Uhr: keine Partie"), days[d], col * 3, col * 3 + 3);
                }
            }
        }
        // Legende: Farbe = Punkte
        const float ly = b.y - pad - 14 * s;
        dl->AddText(f, 12.5f * s, ImVec2(a.x + pad, ly - 2 * s), Theme::u32(c.textMuted), tr("Punkte"));
        const float lx = a.x + pad + 60 * s, lw = 150 * s;
        for (int i = 0; i < 30; ++i)
            dl->AddRectFilled(ImVec2(lx + lw * i / 30, ly), ImVec2(lx + lw * (i + 1) / 30, ly + 10 * s), Theme::u32(scoreColor(i / 29.0)));
        dl->AddRect(ImVec2(lx, ly), ImVec2(lx + lw, ly + 10 * s), Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
        dl->AddText(f, 12 * s, ImVec2(lx + lw + 6 * s, ly - 2 * s), Theme::u32(c.textMuted), "0–100 %");
    }
    y += narrow_ ? h + h2 + h3 + 3 * gap : h + gap;

    // --- Eroeffnungsbaum (Eiszapfen-Diagramm) ----------------------------------------------
    {
        struct Node {
            std::string san;
            int n = 0;
            double pts = 0;
            std::vector<Node> kids;
        };
        Node root;
        const int depth = narrow_ ? 4 : 6;  // Handy: weniger Spalten, damit die Zuege lesbar bleiben
        const bool white = treeSide_ == 0;
        for (const SavedGame& g : savedGames_) {
            const GameFacts& gf = gameFacts(g);
            if (!gf.youPlay || gf.youWhite != white || gf.score < 0 || !gf.standardStart || gf.san.empty()) continue;
            Node* cur = &root;
            cur->n++, cur->pts += gf.score;
            for (int i = 0; i < depth && i < static_cast<int>(gf.san.size()); ++i) {
                auto it = std::find_if(cur->kids.begin(), cur->kids.end(), [&](const Node& k) { return k.san == gf.san[static_cast<size_t>(i)]; });
                if (it == cur->kids.end()) {
                    cur->kids.push_back(Node{gf.san[static_cast<size_t>(i)], 0, 0, {}});
                    it = cur->kids.end() - 1;
                }
                cur = &*it;
                cur->n++, cur->pts += gf.score;
            }
        }
        const float th = 380 * s;
        const ImVec2 a(x0, y), b(x0 + W, y + th);
        theme_.box(dl, a, b);
        dl->AddText(sf, 16 * s, ImVec2(a.x + pad, a.y + pad), Theme::u32(c.text), tr("Deine Eröffnungen als Baum"));
        {
            const char* labels[2] = {tr("Mit Weiß"), tr("Mit Schwarz")};
            // Handy: Chips unter dem Titel statt daneben
            float cx = narrow_ ? a.x + pad : b.x - pad - chipWidth(labels[0]) - chipWidth(labels[1]) - 8 * s;
            const float chipY = narrow_ ? a.y + pad + 28 * s : a.y + pad - 6 * s;
            for (int i = 0; i < 2; ++i) {
                const std::string id = "##tree" + std::to_string(i);
                if (chip(id.c_str(), labels[i], treeSide_ == i, ImVec2(cx, chipY), 30 * s)) treeSide_ = i;
                cx += chipWidth(labels[i]) + 8 * s;
            }
        }
        const float gx = a.x + pad, gy = a.y + pad + (narrow_ ? 74 : 40) * s, gw = W - 2 * pad, gh = th - pad - (narrow_ ? 74 : 40) * s - pad;
        if (root.n == 0) {
            dl->AddText(f, 15 * s, ImVec2(gx, gy + 10 * s), Theme::u32(c.textMuted), tr("Noch keine beendeten Partien mit dieser Farbe."));
        } else {
            const float colW = gw / (depth + 1);
            std::string hoverText;
            std::function<void(const Node&, int, float, float, const std::string&, int)> drawNode =
                [&](const Node& node, int d, float top, float hgt, const std::string& line, int ply) {
                    const ImVec2 q0(gx + d * colW, top), q1(gx + (d + 1) * colW - 2 * s, top + hgt - 1 * s);
                    const double score = node.n ? node.pts / node.n : 0.5;
                    dl->AddRectFilled(q0, q1, Theme::u32(d == 0 ? c.surfaceRaised : scoreColor(score)));
                    dl->AddRect(q0, q1, Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
                    const std::string label = d == 0 ? std::string(tr("Start")) : figurine(node.san);
                    if (hgt > 18 * s) {
                        dl->PushClipRect(q0, q1, true);
                        dl->AddText(sf, 14 * s, ImVec2(q0.x + 6 * s, q0.y + 3 * s), d == 0 ? Theme::u32(c.text) : IM_COL32(20, 18, 15, 255), label.c_str());
                        if (hgt > 36 * s) {
                            const std::string meta = std::to_string(node.n) + "×  " + std::to_string(static_cast<int>(std::lround(score * 100))) + "%";
                            dl->AddText(f, 12.5f * s, ImVec2(q0.x + 6 * s, q0.y + 20 * s), d == 0 ? Theme::u32(c.textMuted) : IM_COL32(20, 18, 15, 200), meta.c_str());
                        }
                        dl->PopClipRect();
                    }
                    if (ImGui::IsMouseHoveringRect(q0, q1)) {
                        hoverText = (line.empty() ? std::string(tr("Alle Partien")) : line) + "\n" + std::to_string(node.n) +
                                    tr(" Partien, ") + std::to_string(static_cast<int>(std::lround(score * 100))) + tr(" % Punkte");
                        const OpeningMatch om = identifyOpening([&] {
                            std::vector<std::string> v;
                            std::istringstream in(line);
                            std::string t;
                            while (in >> t)
                                if (t.find('.') == std::string::npos) v.push_back(t);
                            return v;
                        }());
                        if (om.opening && !line.empty()) hoverText += "\n" + om.opening->displayName(english());
                    }
                    std::vector<const Node*> kids;
                    for (const Node& k : node.kids) kids.push_back(&k);
                    std::sort(kids.begin(), kids.end(), [](const Node* l, const Node* r) { return l->n > r->n; });
                    float t = top;
                    for (const Node* k : kids) {
                        const float kh = hgt * static_cast<float>(k->n) / node.n;
                        std::string next = line;
                        if (ply % 2 == 0) next += (next.empty() ? "" : " ") + std::to_string(ply / 2 + 1) + ".";
                        next += " " + k->san;
                        if (kh >= 3 * s) drawNode(*k, d + 1, t, kh, next, ply + 1);
                        t += kh;
                    }
                };
            drawNode(root, 0, gy, gh, "", 0);
            if (!hoverText.empty()) ImGui::SetTooltip("%s", hoverText.c_str());
        }
        y += th + gap;
    }
    return y;
}

// ===========================================================================
// Training: Verlauf der letzten 30 Tage
// ===========================================================================

void GuiApp::drawTrainingProgress(ImVec2 a, ImVec2 b) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const float pad = 16 * s;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    ImFont* f = ImGui::GetFont();
    theme_.box(dl, a, b);
    dl->AddText(sf, 16 * s, ImVec2(a.x + pad, a.y + pad), Theme::u32(c.text), tr("Dein Training der letzten 30 Tage"));
    // Legende rechts oben
    {
        struct L {
            ImVec4 col;
            const char* t;
        };
        const L items[3] = {{c.qBest, tr("gelöst")}, {c.qBlunder, tr("nicht gelöst")}, {c.accent, tr("sitzen")}};
        float lx = b.x - pad;
        const float ly = narrow_ ? a.y + pad + 26 * s : a.y + pad;  // Handy: Legende unter dem Titel
        for (int i = 2; i >= 0; --i) {
            const float tw = f->CalcTextSizeA(13 * s, FLT_MAX, 0.0f, items[i].t).x;
            lx -= tw;
            dl->AddText(f, 13 * s, ImVec2(lx, ly + 1 * s), Theme::u32(c.text), items[i].t);
            lx -= 18 * s;
            dl->AddRectFilled(ImVec2(lx, ly + 3 * s), ImVec2(lx + 12 * s, ly + 15 * s), Theme::u32(items[i].col));
            dl->AddRect(ImVec2(lx, ly + 3 * s), ImVec2(lx + 12 * s, ly + 15 * s), Theme::u32(c.ink), 0.0f, 0, 1.0f * s);
            lx -= 16 * s;
        }
    }
    const int days = 30;
    std::vector<std::string> keys;
    const std::time_t now = std::time(nullptr);
    for (int i = days - 1; i >= 0; --i) {
        const std::time_t t = now - static_cast<std::time_t>(i) * 24 * 3600;
        std::tm tm{};
        tm = env::localTime(t);
        char buf[16];
        std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tm);
        keys.push_back(buf);
    }
    auto get = [](const std::map<std::string, int>& m, const std::string& k) {
        const auto it = m.find(k);
        return it == m.end() ? 0 : it->second;
    };
    int maxBar = 1, maxLearned = 1;
    for (const std::string& k : keys) {
        maxBar = std::max(maxBar, get(training_.solvedOn, k) + get(training_.failedOn, k));
        maxLearned = std::max(maxLearned, get(training_.learnedOn, k));
    }
    const float gx = a.x + pad, gy0 = a.y + pad + (narrow_ ? 58 : 34) * s, gy1 = b.y - pad - 18 * s, gw = b.x - a.x - 2 * pad;
    dl->AddLine(ImVec2(gx, gy1), ImVec2(gx + gw, gy1), Theme::u32(c.ink), 1.5f * s);
    const float slot = gw / days;
    std::vector<ImVec2> learnedLine;
    int lastLearned = 0;
    bool any = false;
    for (int i = 0; i < days; ++i) {
        const std::string& k = keys[static_cast<size_t>(i)];
        const int sv = get(training_.solvedOn, k), fl = get(training_.failedOn, k);
        any |= sv + fl > 0;
        const float x0 = gx + slot * i + slot * 0.18f, x1 = gx + slot * (i + 1) - slot * 0.18f;
        const float hs = (gy1 - gy0) * sv / maxBar, hf2 = (gy1 - gy0) * fl / maxBar;
        if (sv) theme_.box(dl, ImVec2(x0, gy1 - hs), ImVec2(x1, gy1), c.qBest, 1.0f);
        if (fl) theme_.box(dl, ImVec2(x0, gy1 - hs - hf2), ImVec2(x1, gy1 - hs), c.qBlunder, 1.0f);
        if (training_.learnedOn.count(k)) lastLearned = get(training_.learnedOn, k);
        learnedLine.emplace_back(gx + slot * (i + 0.5f), gy1 - (gy1 - gy0) * lastLearned / maxLearned);
        if (ImGui::IsMouseHoveringRect(ImVec2(gx + slot * i, gy0), ImVec2(gx + slot * (i + 1), gy1)))
            ImGui::SetTooltip(tr("%s.%s.: %d gelöst, %d nicht gelöst, %d sitzen"), k.substr(8, 2).c_str(), k.substr(5, 2).c_str(), sv, fl,
                              lastLearned);
        if (i % 7 == 0) {
            const std::string d = k.substr(8, 2) + "." + k.substr(5, 2) + ".";
            dl->AddText(f, 12 * s, ImVec2(gx + slot * i, gy1 + 3 * s), Theme::u32(c.textMuted), d.c_str());
        }
    }
    if (lastLearned > 0 || maxLearned > 1)
        dl->AddPolyline(learnedLine.data(), static_cast<int>(learnedLine.size()), Theme::u32(c.accent), ImDrawFlags_None, 3.0f * s);
    if (!any)
        dl->AddText(f, 14.5f * s, ImVec2(gx, gy0 + 10 * s), Theme::u32(c.textMuted),
                    tr("Sobald du Aufgaben löst, wächst hier dein Verlauf – Tag für Tag."));
}

// ===========================================================================
// Bedrohungen: alles, was der Gegner gerade schlagen koennte
// ===========================================================================

std::vector<Move> GuiApp::threatMoves() const {
    std::vector<Move> out;
    const Position& now = game_.position();
    const Color you = bot_ ? opposite(botColor_) : now.sideToMove();
    Position p = now;
    p.setSideToMove(opposite(you));
    p.setEnPassant(NoSquare);
    for (const Move& m : p.legalMoves()) {
        const Piece& target = now.at(m.to);
        if (target.empty() || target.color != you) continue;
        if (std::any_of(out.begin(), out.end(), [&](const Move& o) { return o.from == m.from && o.to == m.to; })) continue;
        out.push_back(m);
    }
    return out;
}

}  // namespace chess::ui
