#include "engine/practice.hpp"

#include "core/piece_type.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <sstream>

namespace chess {

// ===========================================================================
// Aufgaben-Sammlung
// ===========================================================================

namespace {

struct RawPuzzle {
    const char* fen;
    const char* line;
    int rating;
    const char* theme;
};

const RawPuzzle kRawPuzzles[] = {
#include "core/puzzle_bank.inc"
};

}  // namespace

const std::vector<BankPuzzle>& puzzleBank() {
    static const std::vector<BankPuzzle> bank = [] {
        std::vector<BankPuzzle> out;
        for (const RawPuzzle& r : kRawPuzzles) {
            BankPuzzle p;
            p.fen = r.fen;
            std::istringstream ss(r.line);
            for (std::string u; ss >> u;) p.line.push_back(u);
            p.rating = r.rating;
            p.theme = r.theme;
            if (!p.line.empty()) out.push_back(std::move(p));
        }
        return out;
    }();
    return bank;
}

int pickBankPuzzle(int rating, const std::vector<int>& used, std::mt19937& rng) {
    const auto& bank = puzzleBank();
    std::vector<int> pool;
    // Erst eng um die Zielschwierigkeit suchen, dann immer weiter
    for (int window = 100; window <= 3000 && pool.empty(); window *= 2)
        for (int i = 0; i < static_cast<int>(bank.size()); ++i)
            if (std::abs(bank[static_cast<size_t>(i)].rating - rating) <= window &&
                std::find(used.begin(), used.end(), i) == used.end())
                pool.push_back(i);
    if (pool.empty()) return -1;
    return pool[rng() % pool.size()];
}

std::string puzzleThemeName(const std::string& theme) {
    if (isMateTheme(theme)) return "Matt in " + theme.substr(4);
    if (theme == "material") return "Material gewinnen";
    return "Vorteil erspielen";
}

int updatePuzzleRating(int player, int puzzle, bool solved, int ratedSoFar) {
    const double expected = 1.0 / (1.0 + std::pow(10.0, (puzzle - player) / 400.0));
    const double k = ratedSoFar < 20 ? 48.0 : 24.0;  // am Anfang findet die Wertung schneller ihren Platz
    const int next = player + static_cast<int>(std::lround(k * ((solved ? 1.0 : 0.0) - expected)));
    return std::clamp(next, 400, 3000);
}

int rushTargetRating(int solvedSoFar) { return 600 + 70 * solvedSoFar; }

// ===========================================================================
// Endspiele
// ===========================================================================

const std::vector<EndgameLesson>& endgameLessons() {
    static const std::vector<EndgameLesson> list = {
        {"Matt mit der Dame", "8/8/8/4k3/8/8/8/4K2Q w - - 0 1", true,
         "Drücke den König mit der Dame an den Rand (ein Springerzug Abstand), dann hilft dein König beim Matt."},
        {"Matt mit zwei Türmen", "8/8/8/4k3/8/8/8/R3K2R w - - 0 1", true,
         "Treppenmatt: Die Türme schieben den König abwechselnd Reihe für Reihe an den Rand."},
        {"Matt mit dem Turm", "8/8/8/4k3/8/8/8/R3K3 w - - 0 1", true,
         "Der Turm sperrt eine Reihe ab, dein König stellt sich dem anderen gegenüber – dann Schach am Rand."},
        {"Matt mit zwei Läufern", "8/8/8/4k3/8/8/8/2B1KB2 w - - 0 1", true,
         "Die Läufer bilden nebeneinander eine Wand. Drängen in eine Ecke, der König hilft mit."},
        {"Bauer zur Dame", "4k3/8/4K3/4P3/8/8/8/8 w - - 0 1", true,
         "Steht dein König vor dem Bauern auf der 6. Reihe, gewinnt er. Achte auf Patt!"},
        {"Quadrat des Bauern", "7k/8/8/8/p7/8/8/4K3 w - - 0 1", false,
         "Halte den schwarzen Bauern auf: Dein König muss ins „Quadrat“ des Bauern laufen."},
        {"Lucena-Stellung", "1K1k4/1P6/8/8/8/8/r7/2R5 w - - 0 1", true,
         "Erst den Turm zur Seite (Schach), dann eine „Brücke bauen“: Turm auf die 4. Reihe."},
        {"Philidor-Stellung", "4k3/8/r7/4PK2/8/8/8/7R b - - 0 1", false,
         "Du bist Schwarz: Turm auf der 6. Reihe halten. Erst wenn der Bauer vorrückt, von hinten Schach geben."},
        {"Springer und Läufer", "8/8/8/4k3/8/8/8/1N2KB2 w - - 0 1", true,
         "Das schwerste Grundmatt: Matt gelingt nur in einer Ecke in der Farbe deines Läufers."},
    };
    return list;
}

// ===========================================================================
// Beruehmte Partien
// ===========================================================================

const std::vector<MasterGame>& masterGames() {
    static const std::vector<MasterGame> list = {
        {"Die Opernpartie", "Paul Morphy – Herzog Karl & Graf Isouard", "Paris 1858",
         "e4 e5 Nf3 d6 d4 Bg4 dxe5 Bxf3 Qxf3 dxe5 Bc4 Nf6 Qb3 Qe7 Nc3 c6 Bg5 b5 Nxb5 cxb5 Bxb5+ Nbd7 O-O-O Rd8 "
         "Rxd7 Rxd7 Rd1 Qe6 Bxd7+ Nxd7 Qb8+ Nxb8 Rd8#",
         true, "Schnelle Entwicklung schlägt Material: Morphy opfert und setzt mit dem letzten Turm matt."},
        {"Légals Matt", "Légal de Kermeur – Saint Brie", "Paris 1750",
         "e4 e5 Nf3 d6 Bc4 Bg4 Nc3 g6 Nxe5 Bxd1 Bxf7+ Ke7 Nd5#", true,
         "Die Dame wird geopfert – drei Leichtfiguren setzen matt."},
        {"Die Unsterbliche", "Adolf Anderssen – Lionel Kieseritzky", "London 1851",
         "e4 e5 f4 exf4 Bc4 Qh4+ Kf1 b5 Bxb5 Nf6 Nf3 Qh6 d3 Nh5 Nh4 Qg5 Nf5 c6 g4 Nf6 Rg1 cxb5 h4 Qg6 h5 Qg5 "
         "Qf3 Ng8 Bxf4 Qf6 Nc3 Bc5 Nd5 Qxb2 Bd6 Bxg1 e5 Qxa1+ Ke2 Na6 Nxg7+ Kd8 Qf6+ Nxf6 Be7#",
         true, "Weiß gibt beide Türme und die Dame – und setzt mit den kleinen Figuren matt."},
        {"Die Immergrüne", "Adolf Anderssen – Jean Dufresne", "Berlin 1852",
         "e4 e5 Nf3 Nc6 Bc4 Bc5 b4 Bxb4 c3 Ba5 d4 exd4 O-O d3 Qb3 Qf6 e5 Qg6 Re1 Nge7 Ba3 b5 Qxb5 Rb8 Qa4 Bb6 "
         "Nbd2 Bb7 Ne4 Qf5 Bxd3 Qh5 Nf6+ gxf6 exf6 Rg8 Rad1 Qxf3 Rxe7+ Nxe7 Qxd7+ Kxd7 Bf5+ Ke8 Bd7+ Kf8 Bxe7#",
         true, "Angriff gegen den König in der Mitte, gekrönt von einem Damenopfer."},
        {"Rétis Doppelschach", "Richard Réti – Savielly Tartakower", "Wien 1910",
         "e4 c6 d4 d5 Nc3 dxe4 Nxe4 Nf6 Qd3 e5 dxe5 Qa5+ Bd2 Qxe5 O-O-O Nxe4 Qd8+ Kxd8 Bg5+ Kc7 Bd8#", true,
         "Ein Damenopfer, dann Doppelschach und Matt durch den Läufer."},
        {"Königsjagd", "Edward Lasker – George Thomas", "London 1912",
         "d4 e6 Nf3 f5 Nc3 Nf6 Bg5 Be7 Bxf6 Bxf6 e4 fxe4 Nxe4 b6 Ne5 O-O Bd3 Bb7 Qh5 Qe7 Qxh7+ Kxh7 Nxf6+ Kh6 "
         "Neg4+ Kg5 h4+ Kf4 g3+ Kf3 Be2+ Kg2 Rh2+ Kg1 Kd2#",
         true, "Nach dem Damenopfer wird der schwarze König über das ganze Brett bis nach g1 gejagt."},
        {"Die Partie des Jahrhunderts", "Donald Byrne – Bobby Fischer", "New York 1956",
         "Nf3 Nf6 c4 g6 Nc3 Bg7 d4 O-O Bf4 d5 Qb3 dxc4 Qxc4 c6 e4 Nbd7 Rd1 Nb6 Qc5 Bg4 Bg5 Na4 Qa3 Nxc3 bxc3 "
         "Nxe4 Bxe7 Qb6 Bc4 Nxc3 Bc5 Rfe8+ Kf1 Be6 Bxb6 Bxc4+ Kg1 Ne2+ Kf1 Nxd4+ Kg1 Ne2+ Kf1 Nc3+ Kg1 axb6 Qb4 "
         "Ra4 Qxb6 Nxd1 h3 Rxa2 Kh2 Nxf2 Re1 Rxe1 Qd8+ Bf8 Nxe1 Bd5 Nf3 Ne4 Qb8 b5 h4 h5 Ne5 Kg7 Kg1 Bc5+ Kf1 "
         "Ng3+ Ke1 Bb4+ Kd1 Bb3+ Kc1 Ne2+ Kb1 Nc3+ Kc1 Rc2#",
         false, "Der 13-jährige Fischer opfert seine Dame und gewinnt mit einer Mühle aus Läufern und Springer."},
    };
    return list;
}

// ===========================================================================
// Solo-Schach
// ===========================================================================

namespace {

enum class Kind { Pawn, Knight, Bishop, Rook, Queen, Other };

Kind kindOf(const Position& pos, Square s) {
    const Piece& p = pos.at(s);
    if (p.empty()) return Kind::Other;
    const std::string& id = pos.registry().get(p.type).id;
    if (id == "pawn") return Kind::Pawn;
    if (id == "knight") return Kind::Knight;
    if (id == "bishop") return Kind::Bishop;
    if (id == "rook") return Kind::Rook;
    if (id == "queen") return Kind::Queen;
    return Kind::Other;
}

bool pathClear(const Position& pos, Square a, Square b) {
    const int dx = pos.fileOf(b) - pos.fileOf(a), dy = pos.rankOf(b) - pos.rankOf(a);
    const int sx = (dx > 0) - (dx < 0), sy = (dy > 0) - (dy < 0);
    int f = pos.fileOf(a) + sx, r = pos.rankOf(a) + sy;
    while (f != pos.fileOf(b) || r != pos.rankOf(b)) {
        if (!pos.at(pos.square(f, r)).empty()) return false;
        f += sx;
        r += sy;
    }
    return true;
}

// Kann eine Figur der Art k von a nach b ziehen (b besetzt oder nicht, Weg dazwischen frei)?
bool reaches(const Position& pos, Kind k, Square a, Square b) {
    const int dx = pos.fileOf(b) - pos.fileOf(a), dy = pos.rankOf(b) - pos.rankOf(a);
    const int ax = std::abs(dx), ay = std::abs(dy);
    if (ax == 0 && ay == 0) return false;
    switch (k) {
        case Kind::Pawn: return dy == 1 && ax == 1;
        case Kind::Knight: return (ax == 1 && ay == 2) || (ax == 2 && ay == 1);
        case Kind::Bishop: return ax == ay && pathClear(pos, a, b);
        case Kind::Rook: return (ax == 0 || ay == 0) && pathClear(pos, a, b);
        case Kind::Queen: return (ax == ay || ax == 0 || ay == 0) && pathClear(pos, a, b);
        default: return false;
    }
}

std::string boardKey(const Position& pos) {
    std::string k(static_cast<size_t>(pos.squareCount()), '.');
    for (Square s = 0; s < pos.squareCount(); ++s)
        if (!pos.at(s).empty()) k[static_cast<size_t>(s)] = pos.registry().get(pos.at(s).type).symbol;
    return k;
}

int pieceCount(const Position& pos) {
    int n = 0;
    for (Square s = 0; s < pos.squareCount(); ++s) n += pos.at(s).empty() ? 0 : 1;
    return n;
}

}  // namespace

std::vector<Move> soloMoves(const Position& pos) {
    std::vector<Move> out;
    for (Square a = 0; a < pos.squareCount(); ++a) {
        if (pos.at(a).empty()) continue;
        const Kind k = kindOf(pos, a);
        for (Square b = 0; b < pos.squareCount(); ++b) {
            if (b == a || pos.at(b).empty()) continue;
            if (!reaches(pos, k, a, b)) continue;
            Move m;
            m.from = a;
            m.to = b;
            m.flags = FlagCapture;
            out.push_back(m);
        }
    }
    return out;
}

bool soloSolvable(const Position& pos) {
    std::set<std::string> dead;
    std::function<bool(const Position&)> solve = [&](const Position& p) {
        if (pieceCount(p) <= 1) return true;
        const std::string key = boardKey(p);
        if (dead.count(key)) return false;
        for (const Move& m : soloMoves(p)) {
            Position next = p;
            next.place(m.to, next.at(m.from));
            next.clear(m.from);
            if (solve(next)) return true;
        }
        dead.insert(key);
        return false;
    };
    return solve(pos);
}

Position soloChessPosition(int pieces, std::mt19937& rng) {
    auto reg = PieceRegistry::standard();
    const char* ids[] = {"pawn", "knight", "bishop", "rook", "queen"};
    const int weights[] = {3, 3, 3, 3, 1};  // Damen selten, sonst wird es zu leicht
    auto typeId = [&](const char* id) { return *reg->findById(id); };
    auto randomKind = [&]() {
        int total = 0;
        for (int w : weights) total += w;
        int r = static_cast<int>(rng() % static_cast<unsigned>(total));
        for (int i = 0; i < 5; ++i) {
            if (r < weights[i]) return i;
            r -= weights[i];
        }
        return 0;
    };
    pieces = std::clamp(pieces, 2, 10);
    for (int attempt = 0; attempt < 400; ++attempt) {
        Position pos(reg);
        pos.setSideToMove(Color::White);
        // Die letzte uebrige Figur (kein Bauer, damit sie frei stehen kann)
        const int last = 1 + static_cast<int>(rng() % 4);
        pos.place(static_cast<Square>(rng() % 64), Piece{typeId(ids[last]), Color::White});
        bool ok = true;
        while (pieceCount(pos) < pieces && ok) {
            ok = false;
            // Rueckwaerts: eine Figur P auf s hat zuletzt von s' aus eine Figur X auf s geschlagen
            std::vector<Square> occupied;
            for (Square s = 0; s < 64; ++s)
                if (!pos.at(s).empty()) occupied.push_back(s);
            for (int tries = 0; tries < 60 && !ok; ++tries) {
                const Square s = occupied[rng() % occupied.size()];
                const Kind k = kindOf(pos, s);
                const Square from = static_cast<Square>(rng() % 64);
                if (!pos.at(from).empty()) continue;
                if (k == Kind::Pawn && (pos.rankOf(from) == 0 || pos.rankOf(from) == 7)) continue;
                // Vorher: P auf from, X auf s. Weg von from nach s muss frei sein (s selbst ist besetzt).
                Position before = pos;
                before.place(from, pos.at(s));
                const int xi = randomKind();
                if (xi == 0 && (pos.rankOf(s) == 0 || pos.rankOf(s) == 7)) continue;  // Bauer nicht auf Rand-Reihen
                before.place(s, Piece{typeId(ids[xi]), Color::White});
                if (!reaches(before, k, from, s)) continue;
                pos = before;
                ok = true;
            }
        }
        if (ok && pieceCount(pos) == pieces) return pos;
    }
    // Notfall: zwei Figuren, die sich schlagen koennen
    Position pos(reg);
    pos.place(pos.square(0, 0), Piece{typeId("rook"), Color::White});
    pos.place(pos.square(0, 5), Piece{typeId("knight"), Color::White});
    return pos;
}

// ===========================================================================
// Vorgabe
// ===========================================================================

void applyOdds(Position& pos, Color giver, int odds) {
    const int back = giver == Color::White ? 0 : 7, pawnRank = giver == Color::White ? 1 : 6;
    switch (odds) {
        case 1: pos.clear(pos.square(5, pawnRank)); break;  // f-Bauer
        case 2: pos.clear(pos.square(1, back)); break;      // Springer b1/b8
        case 3: pos.clear(pos.square(0, back)); break;      // Turm a1/a8
        case 4: pos.clear(pos.square(3, back)); break;      // Dame
        default: break;
    }
}

// ===========================================================================
// Erfolge
// ===========================================================================

const std::vector<Achievement>& achievements() {
    static const std::vector<Achievement> list = {
        {"firstGame", "Erste Partie", "Spiele eine Partie gegen einen Bot zu Ende."},
        {"firstWin", "Erster Sieg", "Gewinne gegen einen Bot."},
        {"tenWins", "Zehn Siege", "Gewinne zehn Partien."},
        {"beat1200", "Vereinsreif", "Besiege einen Bot mit mindestens 1200 Elo."},
        {"beat1800", "Meisterhaft", "Besiege einen Bot mit mindestens 1800 Elo."},
        {"rating1400", "Aufsteiger", "Erreiche eine Elo von 1400."},
        {"accuracy90", "Präzise", "Spiele eine Partie mit mindestens 90 % Genauigkeit."},
        {"brilliant", "Brillant!", "Finde einen brillanten Zug."},
        {"puzzles10", "Aus Fehlern lernen", "Löse zehn Aufgaben aus deinen eigenen Partien."},
        {"learned5", "Sitzt", "Bringe fünf Aufgaben ins letzte Fach des Karteikastens."},
        {"streak7", "Dranbleiben", "Spiele oder übe sieben Tage in Folge."},
        {"rush10", "Im Rausch", "Löse zehn Aufgaben in einem Puzzle Rush."},
        {"rush25", "Sturm", "Löse 25 Aufgaben in einem Puzzle Rush."},
        {"streak10", "Ohne Fehler", "Löse zehn Aufgaben in Folge in der Puzzle-Serie."},
        {"puzzle1500", "Taktiker", "Erreiche eine Aufgaben-Wertung von 1500."},
        {"coords20", "Brettblick", "Finde 20 Felder im Koordinaten-Training."},
        {"endgames3", "Endspiel-Kenner", "Gewinne oder halte drei Endspiele aus dem Endspiel-Training."},
        {"endgamesAll", "Endspiel-Meister", "Schaffe alle Endspiele aus dem Endspiel-Training."},
        {"master", "Wie ein Meister", "Rate eine berühmte Partie mit höchstens drei Fehlversuchen nach."},
        {"solo5", "Solo", "Löse fünf Solo-Schach-Rätsel."},
        {"opening", "Theoretiker", "Spiele fünf Eröffnungen fehlerfrei."},
    };
    return list;
}

std::vector<std::string> earnedAchievements(const AchievementFacts& f, const std::map<std::string, int>& practice) {
    auto pv = [&](const char* key) {
        const auto it = practice.find(key);
        return it == practice.end() ? 0 : it->second;
    };
    int endgames = 0;
    for (size_t i = 0; i < endgameLessons().size(); ++i)
        if (pv(("endgame" + std::to_string(i)).c_str()) > 0) ++endgames;
    std::vector<std::string> out;
    auto add = [&](const char* id, bool cond) {
        if (cond) out.push_back(id);
    };
    add("firstGame", f.games >= 1);
    add("firstWin", f.wins >= 1);
    add("tenWins", f.wins >= 10);
    add("beat1200", f.bestBeatenElo >= 1200);
    add("beat1800", f.bestBeatenElo >= 1800);
    add("rating1400", f.peakRating >= 1400);
    add("accuracy90", f.bestAccuracy >= 90);
    add("brilliant", f.brilliants >= 1);
    add("puzzles10", f.puzzlesSolved >= 10);
    add("learned5", f.puzzlesLearned >= 5);
    add("streak7", f.dayStreak >= 7);
    add("rush10", pv("rushBest0") >= 10 || pv("rushBest1") >= 10 || pv("rushBest2") >= 10);
    add("rush25", pv("rushBest0") >= 25 || pv("rushBest1") >= 25 || pv("rushBest2") >= 25);
    add("streak10", pv("streakBest") >= 10);
    add("puzzle1500", pv("puzzleRatingPeak") >= 1500);
    add("coords20", pv("coordBest") >= 20);
    add("endgames3", endgames >= 3);
    add("endgamesAll", endgames >= static_cast<int>(endgameLessons().size()));
    add("master", pv("masterClean") >= 1);
    add("solo5", pv("soloSolved") >= 5);
    add("opening", f.openingsClean >= 5);
    return out;
}

}  // namespace chess
