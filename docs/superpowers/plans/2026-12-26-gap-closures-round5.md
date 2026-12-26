# Gap closures round 5: lessons, spectator names, pocket dragging

Gaps from `TODO.md` → Implementation gap audit (remaining skipped list):

1. **21.4 Lessons** — the last "Still open" audit item: bundled annotated
   lesson PGNs plus a lesson browser that steps through comments and
   highlights.
2. **12.4 Spectator list** — only the watcher count ships; players cannot see
   who is watching.
3. **20.3 Drag-to-drop pockets** — Crazyhouse drops are click-only; dragging a
   piece out of the pocket strip onto the board is not supported.

Workflow: one branch + commit per task, merge `--no-ff` into `master`, a final
docs branch to update `TODO.md`/`AGENTS.md`, and push `master`.

## Task 1 — Lessons (branch `phase-21.4-lessons`)

**Files:**
- `core/include/chess/pgn.h`, `core/src/pgn.cpp`
- `client/src/lessons.h`, `client/src/lessons.cpp` (new)
- `client/src/screens/lesson_screen.h`, `client/src/screens/lesson_screen.cpp`
  (new)
- `client/src/screens/board_layout.h`, `client/src/screens/board_layout.cpp`
- `client/src/screens/play_hub_screen.h`, `client/src/screens/play_hub_screen.cpp`
- `client/src/screens/menu_screen.h`, `client/src/screens/menu_screen.cpp`
- `client/src/ui/strings.cpp`
- `assets/lessons.pgn` (new)
- `client/CMakeLists.txt`, `tests/CMakeLists.txt`
- `tests/core/pgn_test.cpp`, `tests/client/lessons_test.cpp` (new),
  `tests/client/board_layout_test.cpp`

**Change:**
- `PgnGame` gains `comments`, parallel to position plies (`moves.size() + 1`):
  comment text before the first move lands at index 0, comment text after a
  move at that move's ply. `parsePgn` records mainline `{...}` comments while
  continuing to skip variations and NAGs; `toPgn` output stays comment-free.
- Pure `client/src/lessons.{h,cpp}`: parse Lichess-style `[%csl ...]` circles
  and `[%cal ...]` arrows out of comments into per-step highlights, strip the
  directives from display text, build `Lesson` records (title from `Event`,
  optional `Description`, start FEN, moves, one step per position including
  the initial one), and `loadLessonsFromDirs` reading the first `lessons.pgn`
  found under `assetRoots()`.
- `assets/lessons.pgn`: several short ASCII annotated lessons (opening
  principles, back-rank mate, knight fork) with comments and highlight
  directives on key plies.
- `LessonScreen`: read-only board screen with the shared composer's new
  `lesson` stack rows, Previous/Next buttons plus Left/Right and `[`/`]`
  stepping, wrapped comment text, last-move highlight and parsed circles/
  arrows, lesson counter, help overlay input gate, Back to Menu via
  `goHome()`. Entry from the play hub left zone and the legacy menu.
- Catalog entries for every new UI literal (`en` + `es`).

**Test:** `tests/core/pgn_test.cpp` comment alignment/nesting/variation cases;
`tests/client/lessons_test.cpp` directive parsing, lesson admission/skip,
bundled asset shape, step/board progression; `tests/client/board_layout_test.cpp`
pins the lesson stack rows.

**Verify:** `cmake --build build`; focused tests `PgnTest|Lessons|BoardLayout|Strings`.

## Task 2 — Spectator names (branch `phase-12.4-spectator-list`)

**Files:**
- `net/include/chess/net/messages.h`, `net/src/protocol.cpp`
- `server/src/match.h`, `server/src/match.cpp`, `server/src/server.cpp`
- `client/src/screens/game_screen.h`, `client/src/screens/game_screen.cpp`
- `client/src/screens/hud.h`, `client/src/screens/hud.cpp`
- `client/src/widgets/player_card.h`, `client/src/widgets/player_card.cpp`
- `client/src/spectators.h` (new, pure formatting helper)
- `client/src/ui/strings.cpp`
- `tests/net/protocol_test.cpp`, `tests/server/spectator_test.cpp`,
  `tests/e2e/spectator_test.cpp`, `tests/client/spectators_test.cpp` (new),
  `tests/CMakeLists.txt`

**Change:**
- Append-only protocol v2: new server message `SpectateListMsg` (next server
  tag) carrying the current watcher display names (bounded entries + names),
  and `SpectateStateMsg` gains a trailing watcher-name list serialized and
  deserialized with the same guards.
- Server `Match` builds the watcher-name list once and broadcasts
  `SpectateListMsg` to both present seats and all watchers whenever the stand
  membership changes (join, leave/stop, disconnect, end/takeback snapshot).
- Client stores the names in `GameScreen`, updates them from the new message
  and snapshot, and renders a compact named spectators line (pure
  `spectators.h` formatting/truncation helper) in the panel without cluttering
  the player cards; count behavior stays intact.

**Test:** wire round-trip + hostile bounds in protocol tests; Match broadcast
on join/leave and snapshot names in server tests; e2e watcher join/leave
updates names for a seat; pure formatting tests.

**Verify:** focused `Protocol|Spectator|Spectators` tests, then full suite.

## Task 3 — Drag-to-drop pockets (branch `phase-20.3-pocket-drag`)

**Files:**
- `client/src/screens/game_screen.h`, `client/src/screens/game_screen.cpp`
- `client/src/widgets/player_card.h`, `client/src/widgets/player_card.cpp`
- `tests/client/widget_test.cpp`, `tests/client/board_interaction_test.cpp`

**Change:**
- Pressing a populated own pocket slot starts a pocket drag; moving beyond the
  existing drag threshold draws the dragged piece at the cursor; releasing on
  a legal drop square sends the drop through the existing `trySendMove` path,
  while releasing elsewhere cancels (click-select fallback still works when
  the press did not become a drag). Pocket premoves stay unsupported.

**Test:** pure pocket drag helper/threshold math in widget tests; screen glue
checked by build + existing Crazyhouse tests.

**Verify:** focused `Widget|BoardInteraction|Crazyhouse` tests, full suite.

## Task 4 — TODO + docs (branch `docs/todo-gap-closures-round5`)

**Files:** `TODO.md`, `AGENTS.md`,
`docs/superpowers/plans/2026-12-26-gap-closures-round5.md`

- Move 21.4 and 12.4 list out of "Still open"/skipped, update 20.3, record the
  round-5 pass, and keep the remaining skipped/deferred list consolidated.

**Verify:** full serial `ctest --test-dir build`; merge each branch with
`--no-ff`; push `master`.
