# C++ Multiplayer Chess

A network multiplayer chess game in C++17 with an SFML GUI. No chess engine or
AI — just complete chess rules plus multiplayer over TCP.

## Quick Start

```sh
cmake -S . -B build && cmake --build build   # build
./build/server/chess-server                   # start server (port 5555)
./build/client/chess-client                   # start client — repeat in a second terminal
```

Open a second terminal and run `chess-client` again. Both players enter a name
and press Enter to connect. The server pairs them automatically.

## Screenshots

| | |
|---|---|
| ![Play hub](docs/screenshots/play_hub.png) | ![Persona select](docs/screenshots/persona_select.png) |
| ![Puzzles](docs/screenshots/puzzles.png) | ![Puzzle Rush](docs/screenshots/puzzle_rush.png) |

The play hub is the app's home: quick-pair time-control cards, variant,
private-challenge and arena/Swiss tournament entries, an open-game lobby, a
collapsible connect drawer, the local bot persona cast, Watch TV (the
highest-rated live game), the offline tools (Daily puzzle, Puzzle Rush,
archive, leaderboard, settings), and the learning tools (analysis board with
the archive-backed opening explorer, PGN import and saved studies).

## Game variants

The variant picker (connect drawer, arena/Swiss lobby) offers the classic game,
Chess960, and four rule-changing variants:

| Variant | Tag | Rules |
|---|---|---|
| Standard | `""` | Classic chess, rated |
| Chess960 | `chess960` | Random back rank rolled at pairing, rated |
| King of the Hill | `kingofthehill` | First king to land on d4/e4/d5/e5 wins |
| Three-check | `threecheck` | First side to give three checks wins |
| Antichess | `antichess` | Captures are forced; lose all pieces (or get stalemated) to win |
| Crazyhouse | `crazyhouse` | Captured pieces join your pocket; drop them back as `N@f3` (pawns never on rank 1/8) |

The rule-changing variants ship **unrated** so no rating class is polluted.
Bots never queue into the rule-changing variants (a UCI engine only knows
standard chess), so Watch/Analyze/Report are hidden for those games.

## Daily / correspondence chess

Daily games are persistent account-vs-account games played at a
days-per-move pace, stored in the server's SQLite database (`--db <path>`)
and resumed across logins and server restarts.

- Open **Daily** from the Play hub. Create a game (variant and
  1/3/7/14 days per move), then share the numeric game id; another account
  joins it with "Join by id". The creator sits White, the joiner Black.
- While Black is open there is no clock and the game is unrated; joining
  starts the deadline clock and marks standard/Chess960 games rated in the
  separate `daily` rating class. Rule-changing variants are unrated.
- Play moves in the dedicated daily board screen (optional move
  confirmation, no premove or live clock pill). Draw offers persist for
  24 h and are answered on the opponent's next open; resigning a waiting
  game cancels it.
- A missed deadline flags the side to move on time. Weekend/holiday pauses
  are not implemented.
- The hub badge and login profile report how many daily games await your
  move. Daily games need an account (guests cannot create or join them).

## Accessibility

- **Board palettes:** Colorblind (white/blue squares, avoiding the red-green axis)
  and High Contrast (pure black/white) are appended to the board theme cycler in
  Settings > Board & pieces.
- **High-contrast UI:** Settings > Accessibility swaps the interface palette to
  near-black surfaces with bright text and saturated status accents.
- **Reduced motion:** disables move animations, board entrance fades, spinner
  rotation and the thinking-dot pulse without changing your saved animation
  settings.
- **UI scale:** 100% / 125% / 150% resizes the window while the logical 960x640
  layout scales to fit. Reset to defaults restores every accessibility option.
- Keyboard focus ring/order across every screen is deferred to a later update.

## Internationalization

- The client ships a string table (`client/src/ui/strings.{h,cpp}`) with English
  (default) and Spanish (`es`) locales; switch languages in
  Settings > Gameplay > Language. The choice persists in `general.language`
  (`en`/`es`; unknown values fall back to English).
- User-facing client text goes through `ui::strings::tr`/`format`. Server-sent
  messages and protocol strings remain in server English.

## Prerequisites

### CMake and a compiler

- CMake `>= 3.16`
- A C++17 compiler (GCC, Clang; MinGW-w64 on Windows)

### SFML 3

The build first tries `find_package(SFML 3 COMPONENTS graphics window network)`.
If SFML 3 is not found, it falls back to building SFML **3.1.0** from source via
`FetchContent`.

Install a system SFML 3 if your distro ships it:

```sh
# Debian / Ubuntu
sudo apt install libsfml-dev
```

```sh
# Fedora (note: ships SFML 2.x, which is too old — the fallback will kick in)
sudo dnf install SFML-devel
```

If the fallback build is used, you additionally need the development headers for
SFML's dependencies (Fedora names shown):

```sh
sudo dnf install freetype-devel libX11-devel libXrandr-devel \
    libXcursor-devel libXi-devel systemd-devel
```

Debian/Ubuntu equivalents: `libfreetype-dev libx11-dev libxrandr-dev
libxcursor-dev libxi-dev libudev-dev`.

The `SFML_USE_SYSTEM_DEPS` option is forced `OFF` for the fallback build so the
remaining bundled dependencies (FreeType, HarfBuzz, MbedTLS, libssh2) are
fetched automatically.

### GoogleTest

Fetched automatically via `FetchContent` (tag `v1.17.0`). Requires network
access on the first configure.

## Building

```sh
cmake -S . -B build
cmake --build build
```

Artifacts:

- `build/server/chess-server`
- `build/client/chess-client`
- `build/tests/chess-tests`

### CMake Presets

Presets are available for common configurations:

```sh
cmake --preset default          # Debug build (default)
cmake --preset release          # Release build (-O2 -DNDEBUG)
cmake --preset ci               # Release + strict warnings
cmake --build --preset default  # build with preset
```

## Running the tests

```sh
ctest --test-dir build
```

Continuous integration runs the same suite (GitHub Actions, GCC and Clang
on Ubuntu, Apple Clang on macOS with Homebrew SQLite/SFML, plus MinGW-w64
on Windows — see `.github/workflows/ci.yml`; the test suite is fully
headless, no display or audio device needed).

## Platform support

| Platform | Status |
|---|---|
| Linux | Fully supported; covered by CI (GCC + Clang builds, full test suite) |
| macOS | Supported; covered by CI (Homebrew SQLite/SFML, build + full test suite). Build locally with `brew install sqlite sfml` and pass both Homebrew prefixes via `CMAKE_PREFIX_PATH` |
| Windows | Supported via MinGW-w64 (MSYS2), covered by CI (build + full test suite). `uci/src/engine.cpp` uses `CreateProcess` with anonymous pipes and a kill-on-close job object, so bots and local play work; Windows tests use compiled C++ mock engines because `CreateProcess` cannot launch shebang scripts directly. MSVC is not CI-covered yet |

Signal handling (SIGINT), home-directory lookup, and background process
spawning are the places portability actually lives in this codebase —
everything else is either C++ standard library or SFML.

## Installing

`cmake --install` puts the two binaries into the bindir and the asset tree
(fonts, piece sets, puzzles) into `<prefix>/share/chess/assets`:

```sh
cmake --install build --prefix /usr/local          # default /usr/local
export CHESS_ASSETS="/usr/local/share/chess/assets"
chess-client &
chess-server --db ~/.chess.db &
```

The installed client looks for the asset tree in `CHESS_ASSETS` first
(checkout repository builds don't need the variable), so `run.sh` remains
the zero-config path for repo builds.

## Docker

A headless server image is two commands away:

```sh
docker build -t chess-server .
docker run -d -p 5555:5555 -v chess-data:/data chess-server \
    --db /data/chess.db
```

`docker-compose.example.yml` ships the same thing as a compose file with a
persistent database volume — copy it to `docker-compose.yml` and
`docker compose up -d`.

## Server Usage

```
chess-server [options]
  --port <N>        Listen port (default: 5555)
  --host <addr>     Bind address (default: 0.0.0.0)
  --max-clients <N> Max simultaneous clients (default: 64)
  --timeout <secs>  Idle timeout in seconds (default: 0 = disabled)
  --log-file <path> Log to file in addition to stdout
  --log-level <L>   Min log level: info, warn, error (default: info)
  --db <path>       SQLite database for accounts, ratings, archive and daily games
  --reports         With --db: list player reports and fair-play flagged games
  --ban <name>      Permanently ban an existing account and exit (requires --db)
  --help            Show this help
```

The server is headless — no GUI, no game state display. It listens for TCP
connections, pairs players into matches, validates moves, and relays messages.
Players can report an opponent from the game-over screen ("Report player"); the
heuristic flag is a rough material-loss + fast-move proxy and never auto-bans.

## Client Usage

```
chess-client
```

The client takes no command-line arguments. It opens on the Play hub; the
Connect drawer takes the server address, port, and your name (or use a quick
pair card / Watch TV, which reuse the saved connection).

## Controls

| Action | How |
|---|---|
| Move a piece | Click the piece, then click the destination square |
| Promote a pawn | Click-click the pawn to the last rank, then pick a piece from the popup |
| Offer a draw | Click the "Draw" button in the right panel |
| Resign | Click the "Resign" button in the right panel |
| Send chat | Click the chat input at the bottom-right, type, press Enter |
| Cancel selection | Press Escape |
| Switch input fields | Tab (on Connect Screen) |

## Project Layout

- `core/` — chess rules engine (pure C++, no I/O)
- `net/` — shared network protocol
- `server/` — headless match server
- `client/` — SFML GUI client
- `assets/pieces/` — piece sprites
- `assets/fonts/` — Inter font files
- `tests/` — GoogleTest suite

## Design

The client's visual language is inspired by chess.com's modern game-hub
conventions — pill buttons, rounded panels, underlined text fields,
inside-squares board coordinates, and a warm-graphite chrome — rebuilt
from scratch on our own design-token palette. No chess.com artwork,
fonts, brand marks, or proprietary colors are used; see
`client/src/ui/theme.h` for the token source and `assets/` for the
bundled art.

## License and attribution

Bundled piece sets live in `assets/pieces/<set>/` (160×160 RGBA PNGs
rasterized from SVGs):

- `cburnett` (default) — Colin M.L. Burnett,
  [CC BY-SA 3.0](https://creativecommons.org/licenses/by-sa/3.0/)
  (lila also lists the set as GPLv2+).
- `merida` — Merida staunton set, Armando Hernandez Marroquin, GPLv2+
  (per lila's COPYING.md).
- `chessnut` — flat geometric set by Alexis Luengas, Apache 2.0
  (upstream `LexLuengas/chessnut-pieces`).

All sprites come from `https://github.com/lichess-org/lila`
(`public/piece/<set>/`); each set directory carries a README.md with the
full source/license note, and the lila COPYING.md table is the
authoritative attribution record.
