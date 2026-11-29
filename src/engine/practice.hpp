#pragma once

// Ueben ohne eigene Partien - was grosse Schachseiten anbieten, hier lokal und ohne Konto:
//  - eingebaute Aufgaben-Sammlung (mit Stockfish erzeugt, tools/puzzle_gen.cpp) fuer Puzzle Rush,
//    Puzzle-Serie und bewertete Aufgaben mit eigener Aufgaben-Wertung
//  - Endspiele zum Ausspielen gegen die Engine
//  - beruehmte Partien zum Mitraten ("Finde den Zug des Meisters")
//  - Solo-Schach: jeder Zug muss schlagen, bis nur eine Figur uebrig ist
//  - Vorgabe-Partien (der Staerkere spielt ohne eine Figur)
//  - Erfolge

#include "core/position.hpp"

#include <map>
#include <random>
#include <string>
#include <vector>

namespace chess {

// --- Aufgaben-Sammlung ------------------------------------------------------------------

struct BankPuzzle {
    std::string fen;
    std::vector<std::string> line;  // UCI, abwechselnd: dein Zug, Antwort, dein Zug ...
    int rating = 1000;              // Schwierigkeit (Elo-artig)
    std::string theme;              // "mate2", "material", "advantage"
};

const std::vector<BankPuzzle>& puzzleBank();

// Eine Aufgabe nahe `rating`, die nicht in `used` steht (-1, wenn keine mehr da ist).
int pickBankPuzzle(int rating, const std::vector<int>& used, std::mt19937& rng);

// "mate2" ja, "material" nein
inline bool isMateTheme(const std::string& theme) {
    return theme.size() > 4 && theme.rfind("mate", 0) == 0 && theme[4] >= '0' && theme[4] <= '9';
}
// "mate2" -> "Matt in 2", "material" -> "Material gewinnen" (Deutsch; Englisch ueber tr())
std::string puzzleThemeName(const std::string& theme);

// Aufgaben-Wertung nach einer bewerteten Aufgabe (Elo, am Anfang schneller beweglich)
int updatePuzzleRating(int player, int puzzle, bool solved, int ratedSoFar);

// Puzzle Rush / Serie: die Schwierigkeit steigt mit jeder geloesten Aufgabe
int rushTargetRating(int solvedSoFar);

// --- Endspiele -------------------------------------------------------------------------

struct EndgameLesson {
    const char* name;  // Deutsch (Englisch ueber tr())
    const char* fen;   // du bist die Seite am Zug
    bool goalWin;      // true: gewinnen (matt setzen), false: Remis halten
    const char* hint;  // kurzer Tipp
};
const std::vector<EndgameLesson>& endgameLessons();

// --- Beruehmte Partien ------------------------------------------------------------------

struct MasterGame {
    const char* name;      // Deutsch (Englisch ueber tr())
    const char* players;   // "Paul Morphy – Herzog Karl & Graf Isouard"
    const char* place;     // "Paris 1858"
    const char* moves;     // SAN, durch Leerzeichen getrennt (ohne Zugnummern)
    bool youWhite;         // welche Seite du spielst (die Gewinnerseite)
    const char* note;      // ein Satz, worum es geht
};
const std::vector<MasterGame>& masterGames();

// --- Solo-Schach -------------------------------------------------------------------------

// Stellung mit `pieces` weissen Figuren (ohne Koenig), die sich durch lauter Schlagzuege bis auf eine
// Figur abraeumen laesst. Rueckwaerts erzeugt, also immer loesbar.
Position soloChessPosition(int pieces, std::mt19937& rng);
// Alle Schlagzuege (jede Figur darf jede andere schlagen; Bauern schlagen schraeg nach oben)
std::vector<Move> soloMoves(const Position& pos);
// Gibt es von hier aus noch einen Weg bis auf eine Figur?
bool soloSolvable(const Position& pos);

// --- Vorgabe ----------------------------------------------------------------------------

// 0 keine, 1 Bauer f, 2 Springer b, 3 Turm a, 4 Dame - aus der Grundstellung von `giver` entfernen
void applyOdds(Position& pos, Color giver, int odds);

// --- Erfolge ------------------------------------------------------------------------------

struct AchievementFacts {
    int games = 0, wins = 0, draws = 0;
    int bestBeatenElo = 0;     // staerkster besiegter Bot
    int rating = 0, peakRating = 0;
    int puzzlesSolved = 0;     // eigene Aufgaben, insgesamt geloest
    int puzzlesLearned = 0;    // im letzten Fach ("sitzt")
    int dayStreak = 0;
    int openingsClean = 0;     // fehlerfrei geuebte Eroeffnungen
    int bestAccuracy = 0;      // beste Genauigkeit in einer Partie
    int brilliants = 0;
};

struct Achievement {
    const char* id;
    const char* title;  // Deutsch (Englisch ueber tr())
    const char* desc;
};
const std::vector<Achievement>& achievements();

// Welche Erfolge gelten jetzt? (practice: Bestwerte aus TrainingData::practice)
std::vector<std::string> earnedAchievements(const AchievementFacts& facts, const std::map<std::string, int>& practice);

}  // namespace chess
