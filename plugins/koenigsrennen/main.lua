-- Königsrennen: eigene Startstellung, kein Schach, Ziel ist die 8. Reihe.
-- Erreicht Weiß zuerst die 8. Reihe, darf Schwarz noch einmal ziehen: schafft er es auch, ist es Remis.

local back = { "queen", "rook", "bishop", "knight", "knight", "bishop", "rook", "queen" }
local second = { "king", "rook", "bishop", "knight", "knight", "bishop", "rook", "king" }

local function kingRank(board, color)
  for _, p in ipairs(board:pieces(color)) do
    if p.id == "king" then return p.y, p.x end
  end
  return 0, 0
end

return {
  on_setup = function(board)
    for x = 1, 8 do
      for y = 1, 8 do board:clear(x, y) end
    end
    -- links Schwarz (a-d), rechts Weiß (e-h)
    for x = 1, 8 do
      local color = x <= 4 and "black" or "white"
      board:set(x, 1, back[x], color)
      board:set(x, 2, second[x], color)
    end
    board:set_side("white")
  end,

  -- Züge, die Schach geben, sind verboten (die SAN endet dann auf + oder #)
  filter_moves = function(board, moves)
    local checking = {}
    for _, lm in ipairs(board:legal_moves()) do
      if lm.san and (lm.san:find("+", 1, true) or lm.san:find("#", 1, true)) then
        checking[lm.from_x .. ":" .. lm.from_y .. ":" .. lm.to_x .. ":" .. lm.to_y] = true
      end
    end
    local out = {}
    for _, m in ipairs(moves) do
      if not checking[m.from_x .. ":" .. m.from_y .. ":" .. m.to_x .. ":" .. m.to_y] then out[#out + 1] = m end
    end
    return out
  end,

  check_end = function(board, info)
    local wy = kingRank(board, "white")
    local by, bx = kingRank(board, "black")
    if wy == 8 and by == 8 then return "draw", lang == "en" and "Both kings arrived" or "Beide Könige im Ziel" end
    if by == 8 then return "black", lang == "en" and "Black king reached the 8th rank" or "Schwarzer König auf der 8. Reihe" end
    if wy == 8 then
      -- Schwarz bekommt noch einen Zug, wenn sein König die 8. Reihe sofort erreichen kann
      if board:side() == "black" and by == 7 then
        for _, lm in ipairs(board:legal_moves()) do
          if lm.from_x == bx and lm.from_y == by and lm.to_y == 8 then return end
        end
      end
      return "white", lang == "en" and "White king reached the 8th rank" or "Weißer König auf der 8. Reihe"
    end
  end,
}
