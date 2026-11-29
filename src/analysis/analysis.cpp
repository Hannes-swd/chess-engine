#include "analysis/analysis.hpp"

#include "core/notation.hpp"
#include "core/tactics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace chess {

// ===========================================================================
// Grundlagen
// ===========================================================================

std::string qualityName(MoveQuality q) {
    switch (q) {
        case MoveQuality::Brilliant: return "Brillant";
        case MoveQuality::Great: return "Sehr gut";
        case MoveQuality::Best: return "Bester Zug";
        case MoveQuality::Excellent: return "Exzellent";
        case MoveQuality::Good: return "Gut";
        case MoveQuality::Inaccuracy: return "Ungenau";
        case MoveQuality::Mistake: return "Fehler";
        case MoveQuality::Miss: return "Verpasst";
        case MoveQuality::Blunder: return "Patzer";
        case MoveQuality::Forced: return "Einziger Zug";
    }
    return "?";
}

bool isError(MoveQuality q) {
    return q == MoveQuality::Inaccuracy || q == MoveQuality::Mistake || q == MoveQuality::Miss ||
           q == MoveQuality::Blunder;
}

double winChance(const Score& s) {
    if (s.mate) return s.winning ? 100.0 : 0.0;
    const double cp = std::clamp(s.value, -1500, 1500);
    return 50.0 + 50.0 * (2.0 / (1.0 + std::exp(-0.00368208 * cp)) - 1.0);
}

double moveAccuracy(double winBefore, double winAfter) {
    const double drop = std::max(0.0, winBefore - winAfter);
    return std::clamp(103.1668 * std::exp(-0.04354 * drop) - 3.1669, 0.0, 100.0);
}

std::string lineText(const Position& start, const std::vector<Move>& moves, size_t maxPlies) {
    Position p = start;
    std::string out;
    for (size_t i = 0; i < moves.size() && i < maxPlies; ++i) {
        const auto legal = p.legalMoves();
        if (std::find(legal.begin(), legal.end(), moves[i]) == legal.end()) break;
        if (p.sideToMove() == Color::White) {
            if (!out.empty()) out += ' ';
            out += std::to_string(p.fullmoveNumber()) + ". ";
        } else if (i == 0) {
            out += std::to_string(p.fullmoveNumber()) + "... ";
        } else {
            out += ' ';
        }
        out += toSan(p, moves[i]);
        p.makeMove(moves[i]);
    }
    if (moves.size() > maxPlies && !out.empty()) out += " …";
    return out;
}

namespace {

std::vector<std::string> sanLine(const Position& start, const std::vector<Move>& moves) {
    Position p = start;
    std::vector<std::string> out;
    for (const Move& m : moves) {
        const auto legal = p.legalMoves();
        if (std::find(legal.begin(), legal.end(), m) == legal.end()) break;
        out.push_back(toSan(p, m));
        p.makeMove(m);
    }
    return out;
}

const char* colorName(Color c) { return c == Color::White ? "Weiß" : "Schwarz"; }


std::string pawns(int cp) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", std::abs(cp) / 100.0);
    std::string s = buf;
    std::replace(s.begin(), s.end(), '.', ',');
    return s;
}

// Welche Figur wird mit diesem Zug geschlagen (oder nullptr)?
const PieceType* capturedBy(const Position& pos, const Move& m) {
    if (!(m.flags & FlagCapture)) return nullptr;
    const Square sq = (m.flags & FlagEnPassant) ? pos.square(pos.fileOf(m.to), pos.rankOf(m.from)) : m.to;
    const Piece& p = pos.at(sq);
    return p.empty() ? nullptr : &pos.registry().get(p.type);
}

// Niedrigste Materialbilanz (aus Sicht von `me`) entlang einer Zugfolge, jeweils nach Zuegen des Gegners.
int worstBalanceAlong(Position p, const std::vector<Move>& line, Color me, size_t maxPlies) {
    int worst = materialBalance(p, me);
    for (size_t i = 0; i < line.size() && i < maxPlies; ++i) {
        const auto legal = p.legalMoves();
        if (std::find(legal.begin(), legal.end(), line[i]) == legal.end()) break;
        const bool opponentMoves = p.sideToMove() != me;
        p.makeMove(line[i]);
        if (opponentMoves) worst = std::min(worst, materialBalance(p, me));
    }
    return worst;
}

// Opfer: Nach dem Zug (und der besten Antwort) hat der Ziehende spuerbar weniger Material als vorher.
bool detectSacrifice(const Position& before, const Move& played, const std::vector<Move>& threatLine, int minLoss) {
    const Color me = before.sideToMove();
    const int start = materialBalance(before, me);
    Position after = before;
    after.makeMove(played);
    const int afterMove = materialBalance(after, me);

    // a) Die gezogene Figur kann mit Gewinn fuer den Gegner geschlagen werden
    const Piece& moved = after.at(played.to);
    if (!moved.empty()) {
        const PieceType& t = after.registry().get(moved.type);
        if (!t.royal && t.value >= 300 && isEnPrise(after, played.to) && afterMove - t.value <= start - minLoss)
            return true;
    }
    // b) Entlang der besten Antwort geht Material verloren (geplante Kombination)
    return worstBalanceAlong(after, threatLine, me, 3) <= start - minLoss;
}

// Englische Figurennamen (Objekt bzw. Satzanfang)
std::string pieceObjectEn(const PieceType& t) {
    if (t.id == "pawn") return "a pawn";
    if (t.id == "knight") return "a knight";
    if (t.id == "bishop") return "a bishop";
    if (t.id == "rook") return "a rook";
    if (t.id == "queen") return "the queen";
    if (t.id == "king") return "the king";
    return "the piece \"" + t.name + "\"";
}

std::string pieceSubjectEn(const PieceType& t) {
    if (t.id == "pawn") return "The pawn";
    if (t.id == "knight") return "The knight";
    if (t.id == "bishop") return "The bishop";
    if (t.id == "rook") return "The rook";
    if (t.id == "queen") return "The queen";
    if (t.id == "king") return "The king";
    return "The piece \"" + t.name + "\"";
}

std::string pawnsEn(int cp) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", std::abs(cp) / 100.0);
    return buf;
}

// Ein Zug in Worten statt Notation: "Der Läufer schlägt einen Springer auf c3." / "The bishop goes to a3."
std::string moveInWords(const Position& pos, const Move& m, bool en) {
    const auto legal = pos.legalMoves();
    if (!m.valid() || std::find(legal.begin(), legal.end(), m) == legal.end()) return {};
    const Piece& p = pos.at(m.from);
    if (p.empty()) return {};
    const PieceRegistry& reg = pos.registry();
    const PieceType& t = reg.get(p.type);
    const std::string sq = std::string(1, char('a' + pos.fileOf(m.to))) + std::to_string(pos.rankOf(m.to) + 1);
    std::string out;
    if (m.flags & FlagCastle) {
        out = en ? "The king castles" : "Der König rochiert";
    } else if (const PieceType* cap = capturedBy(pos, m)) {
        out = en ? pieceSubjectEn(t) + " captures " + pieceObjectEn(*cap) + " on " + sq
                 : pieceNominative(t) + " schlägt " + pieceAccusative(*cap) + " auf " + sq;
    } else {
        out = en ? pieceSubjectEn(t) + " goes to " + sq : pieceNominative(t) + " zieht nach " + sq;
    }
    if (m.promotion != NoPieceType) out += en ? " and promotes" : " und wird umgewandelt";
    Position after = pos;
    after.makeMove(m);
    if (after.inCheck(after.sideToMove()))
        out += after.legalMoves().empty() ? (en ? " – checkmate" : " – schachmatt") : (en ? " with check" : " mit Schach");
    return out + ".";
}

// Bewertung in Worten aus Sicht von `who` ("steht Weiß klar besser")
std::string standingInWords(const Score& s, const std::string& who, bool en) {
    if (s.mate) {
        if (s.winning) return en ? who + " has a forced mate" : who + " hat ein erzwungenes Matt";
        return en ? who + " gets mated" : who + " wird mattgesetzt";
    }
    const int v = s.value;
    if (v >= 300) return en ? who + " is clearly better" : "steht " + who + " klar besser";
    if (v >= 120) return en ? who + " is a bit better" : "steht " + who + " etwas besser";
    if (v > -120) return en ? "the position is about equal" : "ist die Stellung etwa ausgeglichen";
    if (v > -300) return en ? who + " is a bit worse" : "steht " + who + " etwas schlechter";
    return en ? who + " is clearly worse" : "steht " + who + " klar schlechter";
}

// Ueberschrift und Erklaerung in einer Sprache (en = Englisch)
void explainIn(MoveReview& r, const Position& before, const Position& after, const MoveReview* prev, bool en,
               std::string& headline, std::string& explanation) {
    auto L = [en](const char* de, const char* eng) { return std::string(en ? eng : de); };
    const std::string me = en ? (r.mover == Color::White ? "White" : "Black") : colorName(r.mover);
    const std::string opp = en ? (r.mover == Color::White ? "Black" : "White") : colorName(opposite(r.mover));
    const PieceRegistry& reg = before.registry();
    auto object = [&](const PieceType& t) { return en ? pieceObjectEn(t) : pieceAccusative(t); };
    auto subject = [&](const PieceType& t) { return en ? pieceSubjectEn(t) : pieceNominative(t); };
    auto amount = [&](int cp) { return en ? pawnsEn(cp) : pawns(cp); };

    switch (r.quality) {
        case MoveQuality::Brilliant: headline = r.san + L(" ist brillant", " is brilliant"); break;
        case MoveQuality::Great: headline = r.san + L(" ist ein sehr guter Zug", " is a great move"); break;
        case MoveQuality::Best: headline = r.san + L(" ist der beste Zug", " is the best move"); break;
        case MoveQuality::Excellent: headline = r.san + L(" ist exzellent", " is excellent"); break;
        case MoveQuality::Good: headline = r.san + L(" ist gut", " is good"); break;
        case MoveQuality::Inaccuracy: headline = r.san + L(" ist ungenau", " is an inaccuracy"); break;
        case MoveQuality::Mistake: headline = r.san + L(" ist ein Fehler", " is a mistake"); break;
        case MoveQuality::Miss: headline = r.san + L(" verpasst eine Chance", " misses a chance"); break;
        case MoveQuality::Blunder: headline = r.san + L(" ist ein Patzer", " is a blunder"); break;
        case MoveQuality::Forced: headline = r.san + L(" war der einzige Zug", " was the only move"); break;
    }

    std::string text;
    // Zuege in Worten statt langer Notations-Ketten (die stehen weiter im PGN-Kommentar und als Variante)
    const std::string bestWords = r.bestLine.empty() ? std::string() : moveInWords(before, r.bestLine.front(), en);
    const std::string threatWords = r.threatLine.empty() ? std::string() : moveInWords(after, r.threatLine.front(), en);

    switch (r.quality) {
        case MoveQuality::Brilliant: {
            const Piece& moved = after.at(r.played.to);
            const std::string what = moved.empty() ? L("Material", "material") : object(reg.get(moved.type));
            text = en ? me + " sacrifices " + what + ". " + opp +
                            " can take it, but is not better afterwards – the sacrifice is calculated."
                      : me + " opfert " + what + ". " + opp +
                            " kann zugreifen, steht danach aber nicht besser – das Opfer ist durchgerechnet.";
            if (!threatWords.empty()) text += L(" Die beste Antwort darauf: ", " The best reply: ") + threatWords;
            break;
        }
        case MoveQuality::Great: {
            const int gap = r.bestScore.clamped(1500) - (r.secondScore ? r.secondScore->clamped(1500) : 0);
            text = en ? "Only this move holds the position. The next best move would be " + amount(gap) +
                            " pawns worse."
                      : "Nur dieser Zug hält die Stellung. Der nächstbeste Zug wäre um " + amount(gap) +
                            " Bauerneinheiten schlechter.";
            if (!threatWords.empty()) text += L(" Die beste Antwort darauf: ", " The best reply: ") + threatWords;
            break;
        }
        case MoveQuality::Best:
        case MoveQuality::Excellent:
        case MoveQuality::Good: {
            if (r.playedScore.mate && r.playedScore.winning && r.playedScore.value == 0)
                text = L("Schachmatt.", "Checkmate.");
            else if (r.playedScore.mate && r.playedScore.winning)
                text = en ? "Mate in " + std::to_string(r.playedScore.value) + " can no longer be stopped."
                          : "Danach ist das Matt in " + std::to_string(r.playedScore.value) + " nicht mehr aufzuhalten.";
            else if (const PieceType* cap = capturedBy(before, r.played))
                text = L("Schlägt ", "Captures ") + object(*cap) + ".";
            if (r.quality == MoveQuality::Best) {
                if (text.empty()) text = L("Genau der Zug, den die Engine auch wählt.", "Exactly the move the engine picks too.");
            } else {
                text += (text.empty() ? "" : " ") + (r.quality == MoveQuality::Excellent
                                                         ? L("Fast so stark wie ", "Almost as strong as ")
                                                         : L("Ordentlich. Etwas genauer war ", "Decent. A bit more precise was ")) +
                        r.bestSan + ".";
            }
            break;
        }
        case MoveQuality::Forced: text = L("Es gab keinen anderen legalen Zug.", "There was no other legal move."); break;
        default: {
            // Warum war es schlecht?
            if (r.playedScore.mate && !r.playedScore.winning) {
                const std::string n = std::to_string(std::max(1, r.playedScore.value));
                text = en ? "Now " + opp + " can mate in " + n + (n == "1" ? " move" : " moves")
                          : "Danach kann " + opp + " in " + n + " Zügen mattsetzen";
                text += threatWords.empty() ? std::string(".") : ". " + threatWords;
            } else {
                const int lossAlongThreat =
                    materialBalance(after, r.mover) - worstBalanceAlong(after, r.threatLine, r.mover, 3);
                const PieceType* cap = r.threatLine.empty() ? nullptr : capturedBy(after, r.threatLine.front());
                if (cap && lossAlongThreat >= 100 && !r.threatLineSan.empty()) {
                    text = en ? opp + " then wins " + object(*cap) + " (blue arrow): " + threatWords
                              : opp + " gewinnt danach " + object(*cap) + " (blauer Pfeil): " + threatWords;
                } else {
                    // Steht eine eigene Figur danach ungedeckt?
                    for (Square s = 0; s < after.squareCount() && text.empty(); ++s) {
                        const Piece& p = after.at(s);
                        if (p.empty() || p.color != r.mover || reg.get(p.type).royal) continue;
                        if (isEnPrise(after, s) && !isEnPrise(before, s == r.played.to ? r.played.from : s)) {
                            const std::string sq =
                                std::string(1, char('a' + after.fileOf(s))) + std::to_string(after.rankOf(s) + 1);
                            text = en ? subject(reg.get(p.type)) + " on " + sq + " is left hanging."
                                      : subject(reg.get(p.type)) + " auf " + sq + " hängt danach.";
                        }
                    }
                }
                if (text.empty()) {
                    char buf[200];
                    if (en)
                        std::snprintf(buf, sizeof(buf), "%s's winning chances drop from %.0f %% to %.0f %%.", me.c_str(),
                                      r.winBefore, r.winAfter);
                    else
                        std::snprintf(buf, sizeof(buf), "Die Gewinnchance für %s sinkt von %.0f %% auf %.0f %%.",
                                      me.c_str(), r.winBefore, r.winAfter);
                    text = buf;
                }
                if (!threatWords.empty() && text.find(threatWords) == std::string::npos)
                    text += (en ? " " + opp + "'s best reply (blue arrow): " : " Die beste Antwort von " + opp + " (blauer Pfeil): ") +
                            threatWords;
            }
            if (r.quality == MoveQuality::Miss && prev) {
                std::string chance;
                if (r.bestScore.mate && r.bestScore.winning)
                    chance = en ? "mated in " + std::to_string(r.bestScore.value)
                                : "in " + std::to_string(r.bestScore.value) + " Zügen mattsetzen können";
                else if (const PieceType* c2 = r.best.valid() ? capturedBy(before, r.best) : nullptr)
                    chance = en ? "won " + object(*c2) : object(*c2) + " gewinnen können";
                if (en)
                    text = opp + " had just made a mistake with " + prev->san + ". " +
                           (chance.empty() ? std::string("The chance was not used. ")
                                           : "With " + r.bestSan + " you could have " + chance + ". ") +
                           text;
                else
                    text = opp + " hatte gerade mit " + prev->san + " einen Fehler gemacht. " +
                           (chance.empty() ? std::string("Die Gelegenheit blieb ungenutzt. ")
                                           : "Mit " + r.bestSan + " hättest du " + chance + ". ") +
                           text;
            }
            if (!r.bestSan.empty()) {
                text += L(" Besser war ", " Better was ") + r.bestSan + L(" (grüner Pfeil)", " (green arrow)");
                text += bestWords.empty() ? std::string(".") : ": " + bestWords;
                text += (en ? " Then " : " Dann ") + standingInWords(r.bestScore, me, en) + ".";
            }
            break;
        }
    }
    explanation = text;
}

void explain(MoveReview& r, const Position& before, const Position& after, const MoveReview* prev) {
    explainIn(r, before, after, prev, false, r.headline, r.explanation);
    explainIn(r, before, after, prev, true, r.headlineEn, r.explanationEn);
}
}  // namespace

// ===========================================================================
// Analyse
// ===========================================================================

namespace {
// Stellung so, wie `viewer` sie sieht: getarnte Figuren des Gegners werden zu dem, wonach sie aussehen
Position maskedFor(const Position& p, Color viewer) {
    Position m = p;
    const PieceRegistry& reg = m.registry();
    for (Square sq = 0; sq < m.squareCount(); ++sq) {
        const Piece pc = m.at(sq);
        if (pc.empty() || pc.color == viewer || reg.get(pc.type).looksLike.empty()) continue;
        if (const auto t = reg.findById(reg.get(pc.type).looksLike)) m.place(sq, Piece{*t, pc.color}, false);
    }
    return m;
}

// Bewertung aus Sicht der Seite am Zug; ohne Suche (keine Zuege mehr): matt oder patt
Score sideToMoveScore(const std::optional<SearchResult>& e, const Position& p) {
    if (e && !e->lines.empty()) return e->lines.front().score;
    if (p.legalMoves().empty() && p.inCheck(p.sideToMove())) return Score::mateIn(0, false);
    return Score{};
}
}  // namespace

GameAnalysis analyseGame(const Game& game, Engine& engine, const SearchLimits& limits,
                         const QualityThresholds& th, const AnalysisProgress& progress, bool fromMoverView) {
    GameAnalysis out;
    out.engineName = engine.name();
    const int n = game.ply();
    // Sichtweise je Zug: vorher/nachher so, wie der Ziehende es sehen konnte (sonst die echten Stellungen)
    bool anyDisguise = false;
    for (const PieceType& t : game.position().registry().all()) anyDisguise = anyDisguise || !t.looksLike.empty();
    const bool view = fromMoverView && anyDisguise;
    std::vector<Position> viewBefore, viewAfter;
    for (int i = 0; i < n && view; ++i) {
        const Color mover = game.positionAt(i).sideToMove();
        viewBefore.push_back(maskedFor(game.positionAt(i), mover));
        viewAfter.push_back(maskedFor(game.positionAt(i + 1), mover));
    }
    auto beforeOf = [&](int i) -> const Position& { return view ? viewBefore[static_cast<size_t>(i)] : game.positionAt(i); };
    auto afterOf = [&](int i) -> const Position& { return view ? viewAfter[static_cast<size_t>(i)] : game.positionAt(i + 1); };
    std::vector<std::optional<SearchResult>> afterEvals(static_cast<size_t>(view ? n : 0));

    for (int i = 0; i <= n; ++i)
        if (!engine.supportsPosition(game.positionAt(i))) {
            out.error = engine.name() + " kennt diese Variante nicht";
            return out;
        }
    engine.configureStrength(20, 0);  // ein Bot hat die Engine evtl. geschwaecht

    // 1) Jede Stellung mit dem besten Zug bewerten. Den zweitbesten Zug (MultiPV 2, ca. dreimal so
    //    teuer) braucht nur "Sehr gut" – der wird in 2b) gezielt fuer die passenden Zuege nachgerechnet.
    std::vector<std::optional<SearchResult>> evals(static_cast<size_t>(n + 1));
    const int searches = view ? 2 * n + 1 : n + 1;
    const int estTotal = searches + (n + 3) / 4;  // grobe Schaetzung fuer den Fortschrittsbalken
    int doneSearches = 0;
    auto evaluate = [&](const Position& p, std::optional<SearchResult>& into) {
        if (!p.legalMoves().empty()) {
            SearchLimits lim = limits;
            lim.multiPv = 1;
            lim.rootMoves.clear();
            SearchResult r = engine.search(p, lim);
            if (!r.ok) {
                out.error = r.error.empty() ? "Engine-Fehler" : r.error;
                return false;
            }
            into = std::move(r);
        }
        if (progress) progress(++doneSearches, estTotal);
        if (limits.stop && limits.stop->load()) {
            out.error = "Analyse abgebrochen";
            return false;
        }
        return true;
    };
    for (int i = 0; i <= n; ++i) {
        // Letzte Stellung: so, wie die Seite am Zug sie sieht
        const Position& p = i < n ? beforeOf(i) : view ? maskedFor(game.positionAt(n), game.positionAt(n).sideToMove())
                                                       : game.positionAt(n);
        if (!evaluate(p, evals[static_cast<size_t>(i)])) return out;
        if (view && i < n && !evaluate(afterOf(i), afterEvals[static_cast<size_t>(i)])) return out;
    }
    // Bewertung nach Zug i aus Sicht des Ziehenden (Gegner am Zug -> umdrehen)
    auto playedScoreOf = [&](int i) {
        if (view) return sideToMoveScore(afterEvals[static_cast<size_t>(i)], afterOf(i)).negated();
        const Score s = sideToMoveScore(evals[static_cast<size_t>(i + 1)], game.positionAt(i + 1));
        return s.negated();
    };
    auto nextEval = [&](int i) -> const std::optional<SearchResult>& {
        return view ? afterEvals[static_cast<size_t>(i)] : evals[static_cast<size_t>(i + 1)];
    };

    // 2) Bewertungskurve aus Sicht von Weiss
    out.whiteEvals.resize(static_cast<size_t>(n + 1));
    for (int k = 0; k <= n; ++k) {
        const Position& p = game.positionAt(k);
        const Color stm = p.sideToMove();
        Score s;
        const auto& e = evals[static_cast<size_t>(k)];
        if (e && !e->lines.empty())
            s = e->lines.front().score;
        else if (p.legalMoves().empty() && p.inCheck(stm))
            s = Score::mateIn(0, false);
        out.whiteEvals[static_cast<size_t>(k)] = stm == Color::White ? s : s.negated();
    }

    // 2b) Zweitbester Zug nur dort, wo er die Einstufung aendern kann: der beste Zug wurde gespielt,
    //     die Partie ist offen und es ist kein Opfer (dann waere es "Brillant"). Gleiche Tiefe wie
    //     oben, der Hash ist noch warm – das Ergebnis ist dasselbe wie mit MultiPV 2 ueberall.
    std::vector<std::optional<Score>> second(static_cast<size_t>(n + 1));
    {
        std::vector<int> need;
        for (int i = 0; i < n; ++i) {
            const auto& e = evals[static_cast<size_t>(i)];
            const Position& before = beforeOf(i);
            if (!e || e->lines.empty() || before.legalMoves().size() < 2) continue;
            const Move played = game.moves()[static_cast<size_t>(i)];
            const Move best = e->bestMove.valid() ? e->bestMove : e->lines.front().move;
            const Score bestScore = e->lines.front().score;
            const Score playedScore = playedScoreOf(i);
            const int cpLoss = std::max(0, bestScore.clamped(th.clamp) - playedScore.clamped(th.clamp));
            const bool isBest = played == best || cpLoss <= th.bestTolerance;
            if (!isBest || winChance(bestScore) >= 90.0 || winChance(playedScore) < 40.0) continue;
            std::vector<Move> threat;
            if (const auto& next = nextEval(i); next && !next->lines.empty())
                threat = next->lines.front().pv.empty() ? std::vector<Move>{next->lines.front().move}
                                                        : next->lines.front().pv;
            if (detectSacrifice(before, played, threat, th.sacrifice)) continue;
            need.push_back(i);
        }
        const int total = searches + static_cast<int>(need.size());
        for (size_t k = 0; k < need.size(); ++k) {
            const int i = need[k];
            // Zweitbester Zug = beste Suche ohne den besten Zug (so rechnet MultiPV 2 intern auch)
            const Position& p = beforeOf(i);
            const auto& e = evals[static_cast<size_t>(i)];
            const Move best = e->bestMove.valid() ? e->bestMove : e->lines.front().move;
            SearchLimits lim = limits;
            lim.multiPv = 1;
            lim.rootMoves = p.legalMoves();
            std::erase(lim.rootMoves, best);
            const SearchResult r = engine.search(p, lim);
            if (!r.ok) {
                out.error = r.error.empty() ? "Engine-Fehler" : r.error;
                return out;
            }
            if (!r.lines.empty()) second[static_cast<size_t>(i)] = r.lines.front().score;
            if (progress) progress(searches + 1 + static_cast<int>(k), total);
            if (limits.stop && limits.stop->load()) {
                out.error = "Analyse abgebrochen";
                return out;
            }
        }
        if (progress) progress(total, total);
    }

    // 3) Jeden Zug einstufen und erklaeren
    for (int i = 0; i < n; ++i) {
        const Position& before = beforeOf(i);  // so, wie der Ziehende es sehen konnte
        const Position& after = afterOf(i);
        MoveReview r;
        r.ply = i;
        r.mover = before.sideToMove();
        r.san = game.sanMoves()[static_cast<size_t>(i)];
        r.played = game.moves()[static_cast<size_t>(i)];

        const auto& e = evals[static_cast<size_t>(i)];
        if (e && !e->lines.empty()) {
            r.best = e->bestMove.valid() ? e->bestMove : e->lines.front().move;
            r.bestScore = e->lines.front().score;
            r.bestLine = e->lines.front().pv.empty() ? std::vector<Move>{r.best} : e->lines.front().pv;
            r.secondScore = second[static_cast<size_t>(i)];
            Position tmp = before;
            if (r.best.valid()) r.bestSan = toSan(tmp, r.best);
            r.bestLineSan = sanLine(before, r.bestLine);
        }
        r.playedScore = playedScoreOf(i);
        if (const auto& next = nextEval(i); next && !next->lines.empty()) {
            r.threatLine = next->lines.front().pv.empty() ? std::vector<Move>{next->lines.front().move}
                                                          : next->lines.front().pv;
            r.threatLineSan = sanLine(after, r.threatLine);
        }

        r.cpLoss = std::max(0, r.bestScore.clamped(th.clamp) - r.playedScore.clamped(th.clamp));
        r.winBefore = winChance(r.bestScore);
        r.winAfter = winChance(r.playedScore);
        r.accuracy = moveAccuracy(r.winBefore, r.winAfter);
        const double drop = std::max(0.0, r.winBefore - r.winAfter);
        const bool isBest = (r.best.valid() && r.played == r.best) || r.cpLoss <= th.bestTolerance;

        if (before.legalMoves().size() == 1)
            r.quality = MoveQuality::Forced;
        else if (isBest)
            r.quality = MoveQuality::Best;
        else if (drop <= th.excellent)
            r.quality = MoveQuality::Excellent;
        else if (drop <= th.good)
            r.quality = MoveQuality::Good;
        else if (drop <= th.inaccuracy)
            r.quality = MoveQuality::Inaccuracy;
        else if (drop <= th.mistake)
            r.quality = MoveQuality::Mistake;
        else
            r.quality = MoveQuality::Blunder;

        // Besonders gute Zuege: nur wenn die Partie noch offen ist
        if (r.quality == MoveQuality::Best && r.winBefore < 90.0 && r.winAfter >= 40.0) {
            r.sacrifice = detectSacrifice(before, r.played, r.threatLine, th.sacrifice);
            if (r.sacrifice)
                r.quality = MoveQuality::Brilliant;
            else if (r.secondScore && r.bestScore.clamped(th.clamp) - r.secondScore->clamped(th.clamp) >= th.greatGap)
                r.quality = MoveQuality::Great;
        }

        // Verpasst: der Gegner hat gerade gepatzt, und die Chance wurde nicht genutzt
        const MoveReview* prev = out.moves.empty() ? nullptr : &out.moves.back();
        if (prev && (prev->quality == MoveQuality::Mistake || prev->quality == MoveQuality::Blunder) &&
            (r.quality == MoveQuality::Mistake || r.quality == MoveQuality::Blunder ||
             (r.quality == MoveQuality::Inaccuracy && r.winBefore >= 70.0)))
            r.quality = MoveQuality::Miss;

        explain(r, before, after, prev);
        out.moves.push_back(std::move(r));
    }

    // 4) Zusammenfassung pro Spieler und Vorteilsverteilung
    for (Color c : {Color::White, Color::Black}) {
        PlayerSummary& s = c == Color::White ? out.white : out.black;
        double acc = 0;
        int loss = 0;
        for (const MoveReview& r : out.moves) {
            if (r.mover != c) continue;
            ++s.moves;
            acc += r.accuracy;
            loss += r.cpLoss;
            ++s.counts[static_cast<size_t>(r.quality)];
        }
        if (s.moves) {
            s.accuracy = acc / s.moves;
            s.avgCpLoss = loss / s.moves;
        }
    }
    int w = 0, b = 0, eq = 0;
    for (const Score& s : out.whiteEvals) {
        const double wc = winChance(s);
        if (wc > 60.0)
            ++w;
        else if (wc < 40.0)
            ++b;
        else
            ++eq;
    }
    const double total = std::max(1, w + b + eq);
    out.whiteBetter = 100.0 * w / total;
    out.blackBetter = 100.0 * b / total;
    out.balanced = 100.0 * eq / total;

    out.ok = true;
    return out;
}

// ===========================================================================
// Ausgabe
// ===========================================================================

namespace {

Score whiteView(const MoveReview& r) { return r.mover == Color::White ? r.playedScore : r.playedScore.negated(); }

std::string pad(std::string s, size_t width) {
    size_t visible = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++visible;
    if (visible < width) s.append(width - visible, ' ');
    return s;
}

}  // namespace

std::vector<std::string> pgnComments(const GameAnalysis& a) {
    std::vector<std::string> out;
    for (const MoveReview& r : a.moves) {
        const bool matedNow = r.playedScore.mate && r.playedScore.value == 0;
        std::string c = matedNow ? qualityName(r.quality) + " – Matt"
                                 : "[%eval " + whiteView(r).toPgnEval() + "] " + qualityName(r.quality);
        if (isError(r.quality) && !r.bestSan.empty()) c += " – besser: " + r.bestSan;
        out.push_back(std::move(c));
    }
    return out;
}

std::string formatAnalysis(const Game& game, const GameAnalysis& a) {
    if (!a.ok) return "Analyse fehlgeschlagen: " + a.error + "\n";

    std::string out = "Analyse mit " + a.engineName + "\n\n";
    int number = game.startPosition().fullmoveNumber();
    for (const MoveReview& r : a.moves) {
        std::string label = std::to_string(number) + (r.mover == Color::White ? ". " : "... ") + r.san;
        std::string line = "  " + pad(label, 14) + pad(qualityName(r.quality), 14) + pad(whiteView(r).toString(), 9);
        if (isError(r.quality) && !r.bestSan.empty()) line += "besser: " + r.bestSan + " (" + r.bestScore.toString() + ")";
        out += line + "\n";
        if (r.mover == Color::Black) ++number;
    }

    out += "\n";
    for (Color c : {Color::White, Color::Black}) {
        const PlayerSummary& s = a.summary(c);
        if (s.moves == 0) continue;
        char buf[200];
        std::snprintf(buf, sizeof(buf),
                      "%s Genauigkeit %.1f %%, Ø Verlust %d cp, %d Patzer, %d Fehler, %d ungenau, %d verpasst\n",
                      c == Color::White ? "  Weiß:   " : "  Schwarz:", s.accuracy, s.avgCpLoss,
                      s.counts[static_cast<size_t>(MoveQuality::Blunder)],
                      s.counts[static_cast<size_t>(MoveQuality::Mistake)],
                      s.counts[static_cast<size_t>(MoveQuality::Inaccuracy)],
                      s.counts[static_cast<size_t>(MoveQuality::Miss)]);
        out += buf;
    }
    return out;
}

}  // namespace chess
