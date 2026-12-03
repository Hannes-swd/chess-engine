#include "engine/engine.hpp"

namespace chess {

bool isStandardChessPosition(const Position& pos) {
    if (pos.width() != 8 || pos.height() != 8) return false;
    static const char* const kIds[] = {"pawn", "knight", "bishop", "rook", "queen", "king"};
    const auto& types = pos.registry().all();
    if (types.size() != 6) return false;
    for (size_t i = 0; i < types.size(); ++i)
        if (types[i].id != kIds[i] || types[i].customMoves) return false;
    // Stockfish verkraftet nur Stellungen, die im echten Schach vorkommen koennen. Mods wie eine
    // "Bauernwand" (16 Bauern je Seite) bringen ihn sonst zum Absturz – dann rechnet die eingebaute Engine.
    int kings[2] = {}, pawns[2] = {}, pieces[2] = {};
    for (Square s = 0; s < pos.squareCount(); ++s) {
        const Piece& p = pos.at(s);
        if (p.empty()) continue;
        const int c = p.color == Color::White ? 0 : 1;
        const std::string& id = pos.registry().get(p.type).id;
        ++pieces[c];
        if (id == "king") ++kings[c];
        if (id == "pawn") {
            ++pawns[c];
            const int r = pos.rankOf(s);
            if (r == 0 || r == 7) return false;  // Bauer auf der Grundreihe
        }
    }
    for (int c = 0; c < 2; ++c)
        if (kings[c] != 1 || pawns[c] > 8 || pieces[c] > 16) return false;
    // Wer nicht am Zug ist, darf nicht im Schach stehen
    if (pos.inCheck(pos.sideToMove() == Color::White ? Color::Black : Color::White)) return false;
    return true;
}

bool usesStandardRules(const Game& game) {
    const Variant& v = game.variant();
    return v.standardEndRules && v.hooks.onSetup.empty() && v.hooks.filterMoves.empty() &&
           v.hooks.onMovePlayed.empty() && v.hooks.checkGameEnd.empty() && isStandardChessPosition(game.position()) &&
           isStandardChessPosition(game.positionAt(0));  // auch die Startstellung (die Analyse geht alle Stellungen durch)
}

}  // namespace chess
