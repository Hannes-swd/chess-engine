# ChessEngine

[Deutsche Version](README.md)

A chess program for learning, written in C++ – no subscription, no paywall. Play against bots with
their own personality, let Stockfish review every game and see move by move what went well, what
went wrong and what would have been better.

The whole program speaks German and English: switch under **Settings → Language** (or start it with
`--lang en`).

![Game review](docs/en/screenshot-analyse.png)

## Features

- **Home page** – start a game quickly (1 min, 10 min, 3+2), your next puzzle, an opening of the
  day, your last game, the puzzle of the day, a fitting opponent and your recent games at a glance,
  plus your streak of days played.
- **Play against bots** – eight bots from beginner to full Stockfish strength, with playing style
  (aggressive/cautious), randomness, blunders and human-like thinking time. Everything is adjustable
  and can be saved as a profile. You can create your own bots right in the app.
- **Time controls** – bullet, blitz, rapid or your own time with increment.
- **Game review like the big chess sites** – evaluation graph, accuracy, categories from
  *Brilliant* to *Blunder*, an explanation for every move and the better line to play through.
- **Learning aids** – possible moves, dangerous squares, threatened pieces, hints, your own arrows
  and circles. Each aid can be switched off on its own, up to a tournament mode with no help.
- **Training from your own mistakes** – every mistake and blunder from the review becomes a
  "find the better move" puzzle. Spaced repetition: solved puzzles come back after days, missed ones
  soon. Older games can be reviewed afterwards.
- **Practice (like the big chess sites, but local)** – *Puzzle Rush* (3 or 5 minutes, or until three
  mistakes), *Puzzle Streak* and *rated puzzles* with their own puzzle rating, from a built-in collection
  of 400 puzzles (generated with Stockfish, `tools/puzzle_gen.cpp`), *practise the mistakes of a game*
  straight from the analysis, *guess the moves of famous games* (Opera Game, Immortal Game, Game of the
  Century …), *endgames against the engine* (basic mates, opposition, Lucena, Philidor), *coordinate
  training*, *solo chess*, a *board editor* (set up a position → play a bot or analyse it), a *chess clock*
  for a real board and 21 *achievements*. Against bots there are also *odds games* (the bot or you without
  a pawn, knight, rook or queen) and two new variant plugins: *Racing Kings* and *No Castling*.
- **Openings** – more than 100 known lines, shown in the move list and the game list, plus an
  opening trainer where the opponent answers by the book.
- **Rating and statistics** – a local rating against the bots with a history graph, results as a ring,
  accuracy per game and by phase (opening, middlegame, endgame), a mistake map (which squares you
  blunder on), a time-of-day grid, your openings as a tree, results per bot.
- **Charts in the review** – below the evaluation graph a colour strip per move, the material balance
  and the time spent per move (saved as `[%emt]` in the PGN).
- **Threats (T)** – on request, red arrows show everything your opponent could capture right now.
- **Game feel** – sliding pieces, quiet sounds, premoves, draw offers, resume an unfinished game on
  the next start, six board themes and three piece sets (Classic, Diagram, Letters).
- **PGN export and import** – every game as text, with evaluations as comments; open saved games
  (or PGN from the clipboard) again and review them.
- **Lua plugins** – change board size, add new pieces (also with their own move function), the
  starting position, move rules and win conditions. Sandboxed: no access to files, the system or the
  network. Eleven examples are included, among them mate-in-1 puzzles and starts from random
  middlegame positions. Active plugins are sorted by dragging – the top one wins in a conflict.
  Plugins can bring their own piece images, icons and preview pictures and trigger messages, sounds
  and marks; the bots calculate with the plugin rules. The guide is in
  [docs/PLUGINS.en.md](docs/PLUGINS.en.md).

| Game against a bot | Playing through a line (German interface) |
|---|---|
| ![Game](docs/en/screenshot-partie.png) | ![Line](docs/screenshot-variante.png) |

| Puzzles from your own mistakes | Opening trainer |
|---|---|
| ![Training](docs/en/screenshot-training.png) | ![Opening](docs/en/screenshot-eroeffnung.png) |

| Lua plugins | Statistics |
|---|---|
| ![Plugins](docs/en/screenshot-plugins.png) | ![Statistics](docs/en/screenshot-statistik.png) |

## Quick start

Requirements: Windows 10/11, Visual Studio 2022 (C++ workload), CMake ≥ 3.20.

```powershell
git clone <url-of-this-repository> chessengine
cd chessengine
cmake -S . -B build -A x64
cmake --build build --config Release
.\build\Release\chessengine_gui.exe
```

For full strength, [download Stockfish](https://stockfishchess.org/download/) and put the
`stockfish*.exe` into `engines\` in the project folder (details below). Without Stockfish the
built-in, weaker engine plays and reviews.

To hand it on without Visual Studio:

```powershell
cmake --build build --config Release --target package
```

This creates `build\ChessEngine-1.0.0-win64.zip` with the program, bots, plugins and guide. Whoever
unpacks it only has to put Stockfish into the `engines` folder.

More background (German): [Plan](docs/PLAN.md) · [Design](docs/DESIGN.md) ·
[Third-party components](THIRD_PARTY.md). Plugin guide in English: [PLUGINS.en.md](docs/PLUGINS.en.md).

License: [MIT](LICENSE). Bundled libraries keep their own licenses (see
[THIRD_PARTY.md](THIRD_PARTY.md)); Stockfish is not included.

## Building (Windows, Visual Studio 2022)

All libraries are in `third_party/` (Dear ImGui 1.92, SDL 2.30, Lua 5.4), nothing needs to be
downloaded.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Programs in `build\Release\`:

| File | What |
|---|---|
| `chessengine_gui.exe` | **the program** with a window |
| `chessengine_cli.exe` | console version |
| `chessengine_uci.exe` | built-in engine as a UCI program for other chess GUIs |
| `chess_tests.exe`, `chess_ui_tests.exe` | tests |

## Interface

Laid out like the big chess sites, but calmer – with icons (Google Material Icons) and tooltips
almost everywhere instead of text:

- **Top bar** – menu button, logo, game status (who is to move, time, *Rated* / *Unrated*), on the
  right **your rating** with trend, results (wins · draws · losses), engine, light/dark, zen mode
- **Left: navigation** (collapsible, remembers its state) – **Home**, **Play**, **Analysis**,
  **Training**, **Bots**, **Games**, **Statistics**, **Plugins**, **Settings**
- **Middle: board** with player bars, clocks and evaluation bar
- **Right: panel** for the chosen section
  - *Play* → **New game** (time, opponent with estimated rating, colour, big start button, what a
    win/draw/loss is worth) and **Game** (move list, navigation, take back, flip, hint, clear marks,
    resign)
  - *Analysis* – evaluate every position with Stockfish, "better was …", best move as an arrow
  - *Bots* – all bots with estimated rating, play against one, customize a bot
  - *Games* – open saved games, PGN from the clipboard, copy/save PGN, FEN
  - *Settings* – language, look, engine and every learning aid on its own

**Rating:** Games against bots from the normal starting position count, without take-backs and
without hints (the top bar shows whether the current game counts). FIDE formula (K = 40 for the
first 30 games, then 20), saved in `Documents\ChessEngine\profil.json`. Bot strength is an estimate
from skill level/rating limit, blunders and randomness.

Move by click-click or drag & drop. Bot and analysis run in the background, the interface stays
smooth. Finished games are saved automatically to `Documents\ChessEngine\Partien\`.

**Settings:** every aid on/off, saved automatically in `Documents\ChessEngine\einstellungen.json`.
Presets: **Learning** (everything on), **Standard**, **No help** (like a tournament).

| Group | Switches |
|---|---|
| While moving | possible moves (dots), dangerous target squares in red, frame around the target |
| During the game | threatened own pieces, check glow, last move, material balance, hint (H), take back, bot evaluation, own arrows & circles |
| Analysis | evaluation bar, best move as arrow, `?!` `?` `??` in the move list |
| Display | coordinates, dark theme, board theme, piece set, language |

"Dangerous" means the piece loses material there – it is attacked and undefended, or a cheaper
piece can take it (queen attacked by a knight). A defended square that only the king attacks counts
as safe.

**Clock:** it starts with the first move; the increment is added after each of your moves. Below 10
seconds it turns red and shows tenths. Out of time = lost – unless the opponent can no longer mate
at all (then it's a draw). Take back also resets the clocks.

**Human-like bots:** every bot has a tempo – *Instant*, *Fixed* or *Like a human*. Human means the
thinking time is spread randomly between min and max; forced moves, opening moves and recaptures
come faster, complicated positions take longer, and with a clock the bot manages its time. In time
trouble (under 10 s) its chance of a mistake rises by "nervousness". Under **Customize bot** you
can change everything live and save it to `Documents\ChessEngine\Bots`; profiles saved there
replace the templates on start.

**On the board:**

- Click a piece → possible targets appear as dots (captures as rings). **Red** means the piece loses
  material there (can be switched off).
- **Right-click + drag** draws an arrow, **right-click on a square** a circle. Colour: no key green,
  **Shift** red, **Ctrl** blue, **Alt** yellow. The same mark again removes it; a left click or a
  move clears all.
- **Hint (H)**: the engine shows a good move as an arrow (at full strength, also against a bot).

| Key | Action |
|---|---|
| ← → / Home / End | step through moves |
| H | hint for the current move |
| Ctrl+Z | take back (against a bot: until it's your turn again) |
| Ctrl+N | new game |
| F | flip board |
| Z | zen mode (board only) |
| Esc | clear selection |

For screenshots/tests: `chessengine_gui.exe --screenshot image.bmp [--moves "e4 e5 ..."] [--analyse]
[--bot <n>] [--tab 0-10] [--view <ply>] [--marks "e2e4 d5"] [--select f3] [--hint] [--light] [--lang en]`

The console version (`chessengine_cli.exe`) uses German commands: `zuege` (moves), `zurueck` (take
back), `bots`, `bot <n|name> [weiss|schwarz]`, `bot aus` (bot off), `analyse [depth]`,
`engine [path]`, `pgn`, `fen`, `neu` (new), `hilfe` (help), `ende` (quit). Moves in SAN (`e4`,
`Nf3`, `O-O`, `exd5`, `e8=Q`) or coordinates (`e2e4`).

## Adding Stockfish

Stockfish is not part of the project (GPL-3, a separate program). Download it from
<https://stockfishchess.org/download/> and put the `stockfish*.exe` in one of these places:

1. environment variable `CHESSENGINE_STOCKFISH` = path to the exe
2. next to `chessengine_gui.exe` or in an `engines\` folder next to it
3. in `engines\` in the project folder (`chessengine\engines\stockfish.exe`)
4. anywhere on the `PATH` as `stockfish.exe`

Or in **Settings → Engine**.

Without Stockfish the **built-in engine** takes over (alpha-beta, much weaker). In exchange it
understands every variant: other board sizes, plugin pieces, custom rules. Stockfish is only used
for standard chess.

## Bots

Each bot is a JSON file in `bots/` (copied next to the exe when building):

| Field | Meaning |
|---|---|
| `name`, `description` | display (German) |
| `name_en`, `description_en` | display in English |
| `engine` | `auto` (Stockfish if possible), `stockfish`, `builtin` |
| `skill` | Stockfish skill level 0–20 |
| `elo` | > 0: limit Stockfish to this rating (from about 1320) |
| `depth`, `movetimeMs` | search depth / thinking time per move |
| `candidates` | how many candidate moves the engine evaluates (MultiPV) |
| `window` | candidates may be at most this many centipawns worse than the engine move |
| `aggression` | −1 (cautious) … 0 … +1 (aggressive): prefers captures, checks, advances |
| `weights` | `capture`, `check`, `advance`: how strong these preferences are |
| `randomness` | random noise in centipawns |
| `blunderChance` | 0–1: probability of a deliberate mistake (learning mode) |
| `pressureBlunder` | 0–1: extra chance of a mistake with less than 10 s on the clock |
| `tempo` | `{ "mode": "instant" \| "fixed" \| "human", "minMs", "maxMs", "variance" }` – how fast the bot moves |

## Game review

After each game (automatic, can be switched off) Stockfish evaluates every position with the two
best moves. Moves are graded by the **loss in winning chance** (like Lichess/chess.com), not only in
centipawns – a mistake in a balanced position counts more than in one that is long won.

| Symbol | Category | Meaning |
|---|---|---|
| `!!` | Brilliant | best move **and** a sacrifice (material goes, the position stays good) |
| `!` | Great | the only move that holds – the second best is ≥ 1.5 pawns worse |
| ★ | Best move | same as the engine |
| 👍 | Excellent | ≤ 2 % winning chance lost |
| ✓ | Good | ≤ 5 % |
| `?!` | Inaccuracy | ≤ 10 % |
| `?` | Mistake | ≤ 20 % |
| ✕ | Miss | the opponent had just blundered and the chance went unused |
| `??` | Blunder | more than 20 % |
| → | Only move | there was no other legal move |

The **review** shows the evaluation graph (click jumps to the position), the **accuracy** of both
players (Lichess formula), how long who was better, the count per category and a **coach** for every
move: what it does, what the opponent has afterwards, what would have been better. With **Show
better move** and **Opponent's reply** the line is played out move by move on the board (← → to
step, Esc to go back). The move's symbol is also shown on the board.

Exported PGN contains the evaluations as comments (`{[%eval 0.35] …}`) that Lichess and other tools
can read.

## Project layout

```
src/core/        board W×H, pieces as data, move generation, FEN/SAN/PGN, hooks, openings
src/engine/      engine interface, built-in alpha-beta engine, UCI client, bots, rating, training
src/analysis/    game review, move classification, coach explanations (German and English)
src/plugins/     Lua sandbox, plugin API, discovery and ordering
src/ui/          theme, board view, panels (home, play, analysis, training, games, stats, plugins), i18n
src/app/         window and main loop, console app, UCI program, paths
plugins/         the nine example plugins
bots/            bot profiles (JSON)
assets/fonts/    Material Icons (Apache-2.0, see NOTICE.md)
third_party/     Dear ImGui, SDL2, Lua
tests/           perft, rules, variants, engine, bots, analysis, plugins, training, UCI
```

Translations live in `src/ui/i18n.cpp`: the code contains the German texts and `tr()` returns the
English one when English is selected.
