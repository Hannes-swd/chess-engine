-- Rochade verbieten: Königszüge über zwei Linien fallen weg.
return {
  filter_moves = function(board, moves)
    local out = {}
    for _, m in ipairs(moves) do
      local id = board:get(m.from_x, m.from_y)
      if not (id == "king" and math.abs(m.to_x - m.from_x) >= 2) then out[#out + 1] = m end
    end
    return out
  end,
}
