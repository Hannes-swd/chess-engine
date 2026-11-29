-- Geheime Dame: Jede Seite waehlt vor dem ersten Zug heimlich zwei Bauern aus.
-- Diese "geheimen Damen" sehen aus wie Bauern (auf dem Brett und in der Zugliste) und duerfen
-- trotzdem jederzeit wie eine Dame ziehen. Zieht man sie so, dass ein Bauer das nie koennte,
-- ist die Tarnung weg: Sie wird zur normalen Dame. Die Kunst: sie so lange unauffaellig zu lassen,
-- bis der grosse Zug wirklich etwas bringt.

local function is_pawn_move(m, color)
  local dir = color == "white" and 1 or -1
  local home = color == "white" and 2 or 7
  local dx = m.to_x - m.from_x
  local dy = (m.to_y - m.from_y) * dir
  if m.capture then return math.abs(dx) == 1 and dy == 1 end
  return dx == 0 and (dy == 1 or (dy == 2 and m.from_y == home))
end

local function last_rank(y, color)
  return (color == "white" and y == 8) or (color == "black" and y == 1)
end

return {
  on_load = function(rules)
    rules.add_piece{
      id = "geheime_dame",
      name = lang == "en" and "Secret queen" or "Geheime Dame",
      symbol = "G",
      value = 900,
      moves_like = { "queen" },
      looks_like = "pawn",          -- sieht aus wie ein Bauer
    }
    rules.secret_pick{
      piece = "pawn",
      becomes = "geheime_dame",
      count = 2,
      text = lang == "en"
        and "Tap two of your pawns. They become secret queens: they look like pawns but may move like a queen."
        or "Tippe zwei deiner Bauern an. Sie werden zu geheimen Damen: Sie sehen aus wie Bauern, dürfen aber wie eine Dame ziehen.",
    }
    rules.set_name(lang == "en" and "Secret Queen" or "Geheime Dame")
  end,

  on_move = function(board, move)
    local id, color = board:get(move.to_x, move.to_y)
    if id ~= "geheime_dame" then return end
    -- Ein Zug, den ein Bauer nie machen koennte (oder auf die letzte Reihe): Tarnung faellt
    if not is_pawn_move(move, color) or last_rank(move.to_y, color) then
      board:set(move.to_x, move.to_y, "queen", color)
      if ui then
        local who = color == "white" and (lang == "en" and "White" or "Weiß") or (lang == "en" and "Black" or "Schwarz")
        ui.message(lang == "en" and (who .. " reveals a secret queen!") or (who .. " enttarnt eine geheime Dame!"))
        ui.mark(move.to_x, move.to_y, "red")
        ui.sound("check")
      end
    end
  end,
}
