# Writing plugins

[Deutsche Version](PLUGINS.md)

Plugins change the rules inside the game: board size, new pieces, the starting position, which moves
are allowed, what happens after a move and who wins. They are written in **Lua 5.4**.

## Structure

A plugin is a folder with two files (and optional pictures):

```
Documents\ChessEngine\Plugins\
  my_plugin\
    plugin.json   name, description, colour
    main.lua      the rules
    icon.png      optional: square icon (e.g. 256 × 256), shown in the list
    vorschau.png  optional: large picture for the detail page
```

Without `vorschau.png` the detail page shows the plugin's real starting position as a mini board.
Without `icon.png` you get a coloured tile with the first letter. PNG, JPG, BMP and GIF are read;
other file names can be set in plugin.json with `"icon"` and `"preview"`.

On first start the program copies the bundled examples into this folder once. The list in the
**Plugins** section shows exactly what is there: drop a folder in and click **Reload plugins**
(circular arrow), or delete a folder and the plugin disappears. Deleted examples are not created
again (the file `.beispiele` remembers that). Examples you have not edited are updated automatically
with new versions of the program; edited ones are never touched.

### plugin.json

```json
{
  "name": "Mein Plugin",
  "name_en": "My plugin",
  "description": "Ein Satz, was es ändert.",
  "description_en": "One sentence on what it changes.",
  "author": "You",
  "version": "1.0",
  "color": "#3F6E6A"
}
```

`name_en` and `description_en` are optional; without them the English interface shows the German
text (or whatever you wrote in `name` and `description`).

`color` is the plugin's accent colour (frame of the preview, check mark on the detail page, icon
fallback).

Under **What it changes** the detail page lists on its own what the plugin actually does: board
size, new pieces, own or random starting position, move filters, win conditions. For this the plugin
is loaded once as a trial.

Which plugins are active and in which order is decided in the **Plugins** section: "Available" on
the left, "Active – top first" on the right. Drag a plugin (or double-click it) to activate it; in
"Active" you sort by dragging. **The most important one is at the top**: if two plugins want to set
the same thing (starting position, name, a piece), the upper one wins; its rule hooks run first, and
for `check_end` the first result counts. `priority` in plugin.json is no longer needed for this.

### main.lua

`main.lua` returns a table. All functions are optional:

```lua
return {
  on_load      = function(rules) end,                 -- once when the game starts
  on_setup     = function(board) end,                 -- adjust the starting position
  filter_moves = function(board, moves) return moves end,
  on_move      = function(board, move) end,           -- after every move
  check_end    = function(board, info) end,           -- own win/draw condition
}
```

Plugins are activated in the **Plugins** section and apply from the next new game. Games with
plugins are not rated. Stockfish only knows normal chess; with changed rules the bots play and
review with the built-in engine.

## Coordinates

Squares are given as `x, y`, both starting at **1**: `(1, 1)` is a1, `(5, 4)` is e4.
Colours are the strings `"white"` and `"black"`.

## on_load(rules)

This is where pieces and the starting position are set.

| Function | Effect |
|---|---|
| `rules.add_piece{...}` | new piece (see below) |
| `rules.edit_piece("knight", {...})` | change an existing piece, e.g. `{ value = 350 }` |
| `rules.set_start(fen)` | starting position as FEN, also for other board sizes (`"10/10/..."`) |
| `rules.set_name(text)` | name of the variant (above the move list) |
| `rules.standard_end_rules(false)` | switch off mate, stalemate, 50 moves and repetition |
| `rules.piece_ids()` | list of all piece ids |
| `rules.secret_pick{...}` | secret pick before the first move (see below) |

### Pieces

```lua
rules.add_piece{
  id = "dragon",            -- unique
  name = lang == "en" and "Dragon" or "Drache",
  symbol = "D",             -- one letter, unique (for FEN and notation)
  value = 850,              -- value in centipawns (for engine and material display)
  moves_like = { "rook", "knight" },  -- take over move patterns of existing pieces
  promotion = true,         -- pawns may promote to this piece
}
```

More fields: `royal = true` (check and mate refer to this piece), `pawn_like = true` (double step,
en passant, promotion), `castles = true`.

Disguised piece: `looks_like = "pawn"` makes the piece look like a pawn on the board, in the material count and
in the move list, as long as its move could also be a pawn move. A move no pawn could make is written with its
real letter. Only its owner sees a small marker.

### Secret pick

```lua
rules.secret_pick{ piece = "pawn", becomes = "geheime_dame", count = 2, text = "Tap two pawns." }
```

Before the first move each side secretly picks `count` of its own `piece`s, which turn into `becomes`. Bots pick
at random; two players on one device pass it on in between; on Wi-Fi everyone picks on their own device (or in
the browser). Hints, threat arrows and red target squares are off, because they would give the disguise away.

Own pictures for the piece (PNG/JPG in the plugin folder, ideally square with a transparent border):

```lua
image_white = "pieces/dragon_white.png",
image_black = "pieces/dragon_black.png",
-- or image = "dragon.png" for both colours
```

Without a picture the piece is drawn as a disc with its letter. Paths outside the plugin folder
(absolute or with `..`) are rejected.

Own move patterns as steps:

```lua
steps = {
  { 1, 2 },                       -- a jump (dx, dy), mirrored automatically for Black
  { 0, 1, slide = true },         -- slides up to the next obstacle
  { 1, 1, only = "capture" },     -- captures only ("move": only without capturing)
}
```

Or a Lua function for anything that cannot be described as steps. It returns the target squares;
squares with own pieces and moves that leave the own king in check are filtered out by the program:

```lua
moves = function(board, x, y)
  return { { x + 2, y }, { x - 2, y } }
end
```

Standard ids: `pawn`, `knight`, `bishop`, `rook`, `queen`, `king`.

## The board (`board`)

| Method | Result |
|---|---|
| `board:width()`, `board:height()` | board size |
| `board:inside(x, y)` | is the square on the board? |
| `board:get(x, y)` | `id, color` of the piece or `nil` |
| `board:pieces([color])` | list of `{ id, color, x, y }` |
| `board:side()` | who is to move |
| `board:in_check(color)` | is this colour in check? |
| `board:attacked(x, y, color)` | does `color` attack the square? |
| `board:fen()` | position as FEN |
| `board:legal_moves()` | all legal moves of the side to move, each with `san` (e.g. `"Qg7#"`) |
| `board:checkmate()` | is the side to move checkmated? |
| `board:set(x, y, id, color)` | place a piece ¹ |
| `board:clear(x, y)` | empty a square ¹ |
| `board:resize(w, h)` | change board size, clears the board ¹ |
| `board:set_side(color)` | set who is to move ¹ |

¹ Only in `on_setup` and `on_move`. In `filter_moves`, `check_end` and move functions the board is
read-only.

## Moves (`move`)

A move is a table with `from_x`, `from_y`, `to_x`, `to_y`, `capture` (true/false) and optionally
`promotion` (piece id).

`filter_moves(board, moves)` receives all legal moves and returns the list that should apply.
Removing entries forbids moves; new tables add moves.

```lua
filter_moves = function(board, moves)
  local captures = {}
  for _, m in ipairs(moves) do
    if m.capture then captures[#captures + 1] = m end
  end
  if #captures > 0 then return captures end   -- forced capture
  return moves
end
```

## Two languages (`lang`)

The global variable `lang` is `"de"` or `"en"`, depending on the interface language when the game
starts. That way a plugin writes names, messages and reasons in the right language:

```lua
rules.set_name(lang == "en" and "Atomic Chess" or "Atomschach")
return color, lang == "en" and "King on the hill" or "König auf dem Hügel"
```

`opening_name("Italienische Partie")` returns the name of a known opening in the current language
("Italian Game"). It takes the German name.

## Talking to the interface (`ui`)

In `on_setup` and `on_move` there is the table `ui`:

| Function | Effect |
|---|---|
| `ui.message(text)` | message in the status line |
| `ui.sound(name)` | sound: `"move"`, `"capture"`, `"check"`, `"tick"`, `"end"`, `"correct"`, `"wrong"` |
| `ui.mark(x, y, [colour])` | circle on a square; colour `"green"`, `"red"`, `"blue"` or `"yellow"` |
| `ui.arrow(x1, y1, x2, y2, [colour])` | arrow between two squares |

Marks disappear with the next move. The calls only take effect for real moves on the board: when a
bot calculates moves in its head, the plugin rules run too, but produce no messages. Example:
`atomschach` marks exploded squares in red.

## Bots and plugin rules

In games with plugins the built-in engine searches on copies of the game. So every move a bot
considers goes through the same rules as in play: `filter_moves`, `on_move` and `check_end`. A bot
therefore sees that a capture in atomic chess blows up its own king, or that a king move onto the
hill wins. This is slower than normal chess, so bots look at most 4 plies ahead there.

## Puzzle plugins

`"player_moves_first": true` in plugin.json: against a bot you always play the side that is to move
in the starting position (that is how `matt_in_eins` works with both White and Black).

## End of game (`check_end`)

`check_end(board, info)` is asked after every move. `info.ply` is the number of plies played,
`info.last_move` and `info.last_san` describe the last move. Return `"white"`, `"black"` or `"draw"`
and a reason – or nothing, and the game goes on.

```lua
check_end = function(board, info)
  local id, color = board:get(5, 4)
  if id == "king" then return color, lang == "en" and "King on e4" or "König auf e4" end
end
```

## Limits

Plugins run sandboxed:

- no access to files, programs, network or operating system (`io`, `os`, `require`, `load` are
  missing),
- at most 64 MB of memory and a computation limit per call (endless loops are stopped),
- errors only stop the call in question; they appear in the **Plugins** section under
  "Messages from the current game", as does output from `print(...)`.

Available from the Lua standard library: `string`, `table`, `math` and `utf8`.

## Examples

The folder names are German; the plugins themselves are bilingual.

| Folder | shows |
|---|---|
| `riesenbrett` (giant board) | 10×10 board, two new pieces |
| `amazone` (amazon) | a piece made of two move patterns |
| `grashuepfer` (grasshopper) | a piece with its own move function in Lua |
| `zufallsaufstellung` (random setup) | a random starting position every game |
| `matt_in_eins` (mate in one) | puzzles: exactly one mating move, one try (uses `board:checkmate()`) |
| `zufallsmittelspiel` (random middlegame) | start mid-game: one of 93 balanced positions from known openings |
| `koenigshuegel` (king of the hill) | an extra win condition |
| `schlagzwang` (forced capture) | filtering moves |
| `atomschach` (atomic chess) | changing the board after every move |
| `geheime_dame` (secret queen) | disguised piece (`looks_like`) and secret pick (`secret_pick`) |

## Texture packs (your own pieces and boards)

A texture pack only changes the look, not the rules, so it applies everywhere – against bots, in
multiplayer and in puzzles and exercises too. Choose it under **Settings → Appearance → Texture pack**.

A texture pack is a folder in the same plugins folder as the mods, with a `textures.json` instead of
`main.lua`:

```json
{
  "name": "My pack",
  "pieces": {
    "white": { "king": "pieces/white_king.png", "queen": "...", "rook": "...", "bishop": "...",
               "knight": "...", "pawn": "..." },
    "black": { "king": "pieces/black_king.png", "...": "..." }
  },
  "board": { "light": "#E9D3AE", "dark": "#A8784A", "image": "board.png" }
}
```

Everything is optional; missing pieces use the chosen piece set. Use square PNGs with a transparent
border (e.g. 256 × 256). `board.image` covers the whole board; without it, `light` and `dark` are the
square colours. Pieces from mods can be dressed too – just use their id. Paths outside the pack folder
are ignored. After adding a pack, tap “Reload” in the settings. Examples: `holz`, `marmor`, `neon`, `pastell`.

## Modpacks (several mods at once)

A modpack groups several mods – and optionally a texture pack – under one name. “Start” switches on
exactly these mods (all others off) and begins a new game; “Switch on” only sets them.

Easiest way: activate the mods you want on the Mods page, type a name and tap “Save selection”. By
hand: a folder in the plugins folder with `modpack.json`:

```json
{
  "name": "Geheimes Holz",
  "name_en": "Secret wood",
  "description_en": "Two disguised queens per side, played with wooden pieces.",
  "mods": ["geheime_dame"],
  "texture": "holz"
}
```

`mods` lists mod folder names in priority order (top first); `texture` is an optional texture pack
folder. If a mod is missing, the pack starts with the rest and names the missing one. Examples:
`modpack_riesenschlacht`, `modpack_geheimes_holz`, `modpack_explosiver_zwang`.
