// Erzeugt die eingebaute Aufgaben-Sammlung (src/core/puzzle_bank.inc) mit Stockfish.
//
// Vorgehen wie bei grossen Schachseiten: Stockfish spielt Partien gegen sich selbst, macht dabei
// absichtlich ab und zu einen schwaecheren Zug. Kippt die Bewertung dadurch so, dass die andere Seite
// genau EINEN klar gewinnenden Zug hat, wird daraus eine Aufgabe. Die Loesung geht weiter, solange
// jeder eigene Zug eindeutig bleibt (Matt bis zum Ende).
//
// Aufruf: puzzle_gen <stockfish.exe> <anzahl> <ausgabe.inc> [seed]

#include "core/fen.hpp"
#include "core/game.hpp"
#include "core/notation.hpp"
#include "core/openings.hpp"
#include "core/tactics.hpp"
#include "engine/uci_engine.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <random>
#include <set>
#include <sstream>

using namespace chess;

namespace {

constexpr int kGap = 220;   // so viel besser als der zweitbeste Zug muss die Loesung sein (cp)
constexpr int kWin = 230;   // ... und mindestens so gut fuer die Seite am Zug

long long ord(const Score& s) { return s.order(); }

// Ist der beste Zug eindeutig?
bool unique(const SearchResult& r) {
    if (!r.ok || r.lines.empty()) return false;
    const Score& b = r.lines[0].score;
    const bool winning = (b.mate && b.winning) || (!b.mate && b.value >= kWin);
    if (!winning) return false;
    if (r.lines.size() < 2) return true;  // einziger legaler Zug - das ist keine Aufgabe, siehe unten
    const Score& s = r.lines[1].score;
    if (b.mate && b.winning) return !(s.mate && s.winning) && s.clamped(2000) < 300;
    return b.clamped(2000) - s.clamped(2000) >= kGap;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "puzzle_gen <stockfish> <anzahl> <ausgabe.inc> [seed]\n";
        return 1;
    }
    std::string err;
    auto sf = UciEngine::launch(argv[1], err);
    if (!sf) {
        std::cerr << err << "\n";
        return 1;
    }
    const int want = std::atoi(argv[2]);
    std::mt19937 rng(argc > 4 ? static_cast<unsigned>(std::atoi(argv[4])) : 7u);
    std::ofstream out(argv[3], std::ios::binary);
    out << "// Erzeugt von tools/puzzle_gen.cpp mit Stockfish - nicht von Hand bearbeiten.\n"
           "// fen, Loesung (UCI, abwechselnd du / Gegner), Schwierigkeit (Elo), Thema\n";
    std::set<std::string> seen;
    int found = 0, games = 0;
    const auto& book = openings();

    while (found < want) {
        ++games;
        Game game;
        // Eroeffnung: eine zufaellige Theorie-Linie, dann ein paar Zuege lang frei
        const Opening& o = book[rng() % book.size()];
        for (const std::string& san : o.moves) {
            Position p = game.position();
            const auto m = parseMove(p, san);
            if (!m || !game.play(*m)) break;
        }
        sf->newGame();
        std::optional<Score> prev;  // Bewertung vor dem letzten Zug, aus Sicht der Seite, die ihn spielte
        for (int ply = 0; ply < 140 && !game.outcome().over(); ++ply) {
            Position pos = game.position();
            SearchLimits lim;
            lim.depth = 12;
            lim.multiPv = 2;
            const SearchResult r = sf->search(pos, lim);
            if (!r.ok || r.lines.empty()) break;

            // Aufgabe? Der letzte Zug des Gegners hat die Stellung gekippt, jetzt gibt es genau einen Gewinnzug.
            if (prev && game.ply() >= 12 && unique(r) && r.lines.size() >= 2) {
                const Score now = r.lines[0].score;
                const bool swing = prev->clamped(2000) + now.clamped(2000) >= 250;  // prev aus Gegnersicht
                if (swing) {
                    // genauer nachrechnen und die Loesung aufbauen
                    SearchLimits deep;
                    deep.depth = 18;
                    deep.multiPv = 2;
                    Position walk = pos;
                    std::vector<std::string> line;
                    bool ok = true;
                    int mine = 0;
                    bool mate = false;
                    int mateIn = 0;
                    for (int step = 0; step < 4; ++step) {
                        const SearchResult d = sf->search(walk, deep);
                        if (!unique(d)) {
                            ok = step > 0;
                            break;
                        }
                        if (step == 0) {
                            mate = d.lines[0].score.mate;
                            mateIn = d.lines[0].score.value;
                        }
                        const Move m = d.lines[0].move;
                        line.push_back(toUci(walk, m));
                        walk.makeMove(m);
                        ++mine;
                        if (walk.legalMoves().empty()) break;  // Matt
                        if (!mate && mine >= 2) break;         // ohne Matt reichen zwei eigene Zuege
                        SearchLimits reply;
                        reply.depth = 14;
                        const SearchResult rr = sf->search(walk, reply);
                        if (!rr.ok || rr.lines.empty()) {
                            ok = false;
                            break;
                        }
                        // Nach dem Gegnerzug weiter, nur wenn noch eindeutig - sonst endet die Loesung hier
                        Position after = walk;
                        after.makeMove(rr.lines[0].move);
                        if (mate || !after.legalMoves().empty()) {
                            const SearchResult chk = sf->search(after, deep);
                            if (!unique(chk)) break;
                        }
                        line.push_back(toUci(walk, rr.lines[0].move));
                        walk.makeMove(rr.lines[0].move);
                    }
                    if (mate && !walk.legalMoves().empty()) ok = false;  // Matt muss bis zum Ende gehen
                    // Zu viele "Figur haengt einfach"-Aufgaben vermeiden: einzeln Schlagen auf dem Feld des
                    // letzten Gegnerzuges (ohne Matt) nur ab und zu nehmen
                    if (ok && !mate && line.size() == 1 && game.ply() > 0) {
                        Position p1 = pos;
                        const auto first = parseUciMove(p1, line[0]);
                        if (first && first->to == game.moves().back().to && rng() % 100 < 75) ok = false;
                    }
                    if (ok && !line.empty() && line.size() % 2 == 1) {
                        const std::string fen = toFen(pos);
                        if (seen.insert(fen).second) {
                            // Schwierigkeit: laengere Loesungen, stille erste Zuege und Stellungen, die Stockfish
                            // erst mit mehr Tiefe sieht, sind schwerer
                            int findDepth = 1;
                            for (; findDepth < 14; ++findDepth) {
                                SearchLimits t;
                                t.depth = findDepth;
                                const SearchResult tr = sf->search(pos, t);
                                if (tr.ok && toUci(pos, tr.bestMove) == line[0]) break;
                            }
                            Position p0 = pos;
                            const auto first = parseUciMove(p0, line[0]);
                            const bool capture = first && (first->flags & FlagCapture);
                            p0.makeMove(*first);
                            const bool check = p0.inCheck(p0.sideToMove());
                            int rating = 700 + 220 * (mine - 1) + 45 * findDepth;
                            if (!capture && !check) rating += 260;
                            if (check) rating -= 80;
                            rating += static_cast<int>(rng() % 120) - 60;
                            rating = std::clamp(rating, 500, 2600);
                            std::string theme;
                            if (mate) {
                                theme = "mate" + std::to_string(std::max(1, mateIn));
                            } else {
                                const Color me = pos.sideToMove();
                                const int gain = materialBalance(walk, me) - materialBalance(pos, me);
                                theme = gain >= 2 ? "material" : "advantage";
                            }
                            std::string joined;
                            for (const auto& u : line) joined += (joined.empty() ? "" : " ") + u;
                            out << "{\"" << fen << "\", \"" << joined << "\", " << rating << ", \"" << theme << "\"},\n";
                            out.flush();
                            ++found;
                            std::cerr << found << "/" << want << "  (Partie " << games << ")  " << theme << " " << rating
                                      << "\n";
                            break;  // naechste Partie, damit die Sammlung abwechslungsreich bleibt
                        }
                    }
                }
            }

            // Zug waehlen: meist der beste; manchmal (gewollt) einer der Kandidaten einer flachen Suche - solche
            // "menschlichen" Fehler fuehren zu echten Taktiken statt zu einfach haengenden Figuren
            Move choice = r.lines[0].move;
            if (rng() % 100 < 30) {
                SearchLimits shallow;
                shallow.depth = 3 + static_cast<int>(rng() % 4);
                shallow.multiPv = 4;
                const SearchResult s = sf->search(pos, shallow);
                if (s.ok && !s.lines.empty()) choice = s.lines[rng() % s.lines.size()].move;
            }
            // Bestmoegliche Bewertung vor diesem Zug (aus Sicht des Ziehenden): kippt sie danach, war der Zug ein Fehler
            prev = r.lines[0].score;
            if (!game.play(choice)) break;
        }
    }
    std::cerr << "fertig: " << found << " Aufgaben aus " << games << " Partien\n";
    return 0;
}
