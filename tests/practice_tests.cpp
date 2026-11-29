#include "framework.hpp"

#include "core/fen.hpp"
#include "core/game.hpp"
#include "core/notation.hpp"
#include "engine/practice.hpp"

#include <sstream>

using namespace chess;

TEST_CASE(master_games_are_legal_and_end_in_mate) {
    CHECK(masterGames().size() >= 5u);
    for (const MasterGame& g : masterGames()) {
        Game game;
        std::istringstream ss(g.moves);
        bool ok = true;
        for (std::string san; ss >> san;)
            if (!game.play(san)) {
                ok = false;
                break;
            }
        CHECK(ok);
        // Die Gewinnerseite (die du spielst) setzt am Ende matt
        const GameOutcome out = game.outcome();
        CHECK(out.over());
        CHECK(out.result == (g.youWhite ? GameResult::WhiteWins : GameResult::BlackWins));
    }
}

TEST_CASE(endgame_lessons_load) {
    CHECK(endgameLessons().size() >= 8u);
    for (const EndgameLesson& l : endgameLessons()) {
        const Position p = fromFen(PieceRegistry::standard(), l.fen);
        CHECK(!p.legalMoves().empty());
        CHECK(!p.inCheck(opposite(p.sideToMove())));
    }
}

TEST_CASE(puzzle_bank_lines_are_legal) {
    CHECK(puzzleBank().size() >= 50u);
    for (const BankPuzzle& b : puzzleBank()) {
        Position p = fromFen(PieceRegistry::standard(), b.fen);
        CHECK(b.line.size() % 2 == 1);  // endet mit deinem Zug
        for (const std::string& u : b.line) {
            const auto m = parseUciMove(p, u);
            CHECK(m.has_value());
            if (!m) break;
            p.makeMove(*m);
        }
        if (isMateTheme(b.theme)) CHECK(p.legalMoves().empty() && p.inCheck(p.sideToMove()));
    }
    std::mt19937 rng(1);
    std::vector<int> used;
    for (int i = 0; i < 10; ++i) {
        const int pick = pickBankPuzzle(rushTargetRating(i), used, rng);
        CHECK(pick >= 0);
        CHECK(std::find(used.begin(), used.end(), pick) == used.end());
        used.push_back(pick);
    }
}

TEST_CASE(puzzle_rating_moves_toward_result) {
    CHECK(updatePuzzleRating(1000, 1000, true, 0) > 1000);
    CHECK(updatePuzzleRating(1000, 1000, false, 0) < 1000);
    CHECK(updatePuzzleRating(1000, 1600, true, 50) - 1000 > updatePuzzleRating(1000, 600, true, 50) - 1000);
}

TEST_CASE(solo_chess_positions_are_solvable) {
    std::mt19937 rng(42);
    for (int n = 3; n <= 8; ++n) {
        const Position p = soloChessPosition(n, rng);
        int count = 0;
        for (Square s = 0; s < 64; ++s) count += p.at(s).empty() ? 0 : 1;
        CHECK(count == n);
        CHECK(soloSolvable(p));
        CHECK(!soloMoves(p).empty());
    }
}

TEST_CASE(odds_remove_the_right_piece) {
    Game g;
    Position p = g.position();
    applyOdds(p, Color::White, 4);
    CHECK(toFen(p).rfind("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNB1KBNR", 0) == 0);
    Position q = g.position();
    applyOdds(q, Color::Black, 2);
    CHECK(toFen(q).rfind("r1bqkbnr/", 0) == 0);
}

TEST_CASE(achievements_follow_facts) {
    AchievementFacts f;
    f.games = 1;
    f.wins = 1;
    std::map<std::string, int> pr{{"rushBest1", 12}, {"endgame0", 1}, {"endgame2", 1}, {"endgame4", 1}};
    const auto got = earnedAchievements(f, pr);
    auto has = [&](const char* id) { return std::find(got.begin(), got.end(), id) != got.end(); };
    CHECK(has("firstWin"));
    CHECK(has("rush10"));
    CHECK(!has("rush25"));
    CHECK(has("endgames3"));
    CHECK(!has("tenWins"));
}
