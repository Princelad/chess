# Free play + board editing in Analysis (25.3) - design

## Intent

Let the Analysis screen leave the loaded game line: play legal scratch moves
on the board from any shown position, undo/reset, load or paste a FEN, and
return to the game line. Annotations and the opening explorer keep working on
the scratch position.

## Scope

- Pure header `client/src/board_edit.h` (`chess::client::boardedit`):
  - `parseFen(text, variant)` trims ASCII whitespace and parses through
    `Board::fromFen`, stamping the caller's variant (a FEN carries no variant
    tag). Empty/junk returns `nullopt`.
  - `Line` is one free-play scratch line: `start(root)` activates at a root
    board, `play(move)` validates the move against `generateLegalMoves` and
    appends it with SAN, `undo()` pops and replays from root, `reset()` keeps
    the root and clears the chain, `clear()` deactivates. Exposes
    `active()/root()/board()/moves()/sans()/size()/atRoot()`.
- `AnalysisScreen` replaces its explorer-only `exploreBoard_` scratch board
  with one `boardedit::Line scratch_` (plus `scratchBasePly_`), so free play,
  explorer row clicks and Multi-PV previews share one scratch mechanism:
  - Left press/release on the board selects the side-to-move's pieces and
    commits a legal scratch move (click or drag). Promotion uses the shared
    `PromotionState`/`promoStackCell` picker with auto-queen config and
    Q/R/B/N or 1-4 keys.
  - `Undo` / `Reset` / `Game line` buttons sit on a new composer row. Undo and
    Reset act on the scratch chain; Game line clears the scratch (Esc and any
    navigator step do too).
  - The FEN row has a field plus `Load` and `Paste` buttons; Paste reads
    `sf::Clipboard::getString()`, puts the text in the field and loads it.
  - Annotations edit/draw on the shown position: navigator plies keep the
    existing `analysis.<gameHash>.<ply>` keys; scratch positions key by
    `notes::gameHash(rootFen, scratchSans)` at the scratch ply index.
  - The explorer already requests `shownBoard().toFen()` and applies clicked
    rows onto the scratch line, so it now tracks free-play positions.
  - Engine evaluation stays on the navigator position; eval bar/arrows/text
    hide while the scratch line is shown (engine lines/graph remain the game's).
- Composer (`board_layout.cpp`) compacts the analysis stack to fit the two new
  rows: move list 130..370, nav row 380, eval text 416, turn 434, graph
  452/32, toggle 488, free-play buttons 512, FEN field 536, PGN/study field
  561, PGN/study buttons 586, hint `windowHeight - 28`.
- All new labels/statuses go through `ui::strings` (en+es); paint from
  `theme.h` tokens; no protocol/DB changes; `kAppVersion` stays `2.7.0`.

## Contracts kept

- No engine evaluation of scratch positions (explicit scope limit; existing
  eval overlays hide instead of describing another position).
- Existing review/import/study flows reset the scratch line on `loadGame`.
- `theme.h` tokens only; token audit clean; ASCII user-facing strings.

## Tests

- `tests/client/board_edit_test.cpp`: FEN trim/parse/variant stamp/invalid
  refusal; scratch line start/play/undo/reset/clear, SAN chain, illegal move
  refusal, promotion, root retained across reset.
- `tests/client/board_layout_test.cpp`: updated analysis pins plus new
  free-play row and FEN row pins.
- Existing suite + token audit stay green.

## Non-goals

- Engine analysis of free-play positions.
- Saving scratch lines into studies/PGNs.
- Screen render tests (headless suite standing gap).
