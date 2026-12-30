# Adaptive canvas + crisp text (24.1 scaling follow-up) - design

## Intent

Make the desktop client use the whole window instead of zooming a fixed
960x640 canvas into letterbox bands, and stop upscaled glyphs from going
soft. The user picked approach C (adaptive canvas), which pairs with A
(crisp text); both are in scope here.

## Approved direction

- **C - Adaptive canvas:** logical height stays 640; logical width grows
  with the window aspect, and extra width goes to right panels, the hub
  and settings instead of side bands.
- **A - Crisp text (companion):** text is rasterized at the physical
  pixel scale and counter-scaled, so glyphs stay sharp at any zoom.

## Canvas model

Pure module `client/src/canvas_layout.h`:

```cpp
struct CanvasMetrics {
    float width;  // logical width
    float height; // always 640
    float scale;  // physical pixels per logical unit
};
CanvasMetrics canvasForWindow(float pixelW, float pixelH);
```

- `height = 640` always.
- `width = max(960, 640 * pixelW / pixelH)`: the 960-wide layout is the
  floor, extra width comes from aspect.
- Wide windows (aspect >= 1.5): `scale = pixelH / 640`, view fills the
  window exactly (no side bands).
- Narrow/tall windows (aspect < 1.5): `width = 960`,
  `scale = min(pixelW / 960, pixelH / 640)`, letterboxed as today.
- `App` owns the current metrics, updates them on startup and on
  `Resized`, rebuilds the view, and sets `ui::setRenderScale(scale)`.
- Resize never rebuilds a screen. `Screen` gains `virtual void relayout()`
  (default no-op); when logical width changes, `App` calls it on the
  current screen and every screen on the back stack. Screens only
  reposition widgets / recompose layouts; game, engine, network and
  selection state stay untouched.

## Layout rules

### Board screens

- Board geometry does not move: with height fixed at 640 and minimum
  width 960, the board is always 600 px at (20, 20) and `panelX = 640`.
  `BoardView` needs no relayout.
- `composeBoardLayout` receives the live canvas width; only
  `panelWidth` / `panelEdgeWidth` grow (vertical rows stay as pinned).
  The composer remains the single writer; screens pull widget rects from
  it in their `relayout()`.
- Affected: Game, LocalGame, Analysis, Report, Puzzle/Rush, DailyGame,
  Lesson. Screens without a `layoutPanel()`-style hook get one so ctor
  and `relayout()` share the same code path.

### Hub and Settings

- Geometry becomes width formulas that reproduce 960 exactly:
  - Hub: left zone stays at 40; right zone (personas + tool grid) is
    right-anchored/expanded to use the extra width; 960 is pixel-equal.
  - Settings: 80 px outer margins and 40 px gap, each column width
    `(canvasWidth - 160 - 40) / 2`; at 960 this is the current
    380/380 at x = 80 and 500.
- Pure helper functions (in `canvas_layout.h` or the screens' headers)
  so both are headless-testable.

### Fixed compositions and list screens

- List panels already centered at 960 (Leaderboard, History, Daily list,
  Friends, Lobby, Profile, Tournament) keep their width and center at
  `(canvasWidth - panelWidth) / 2` -> identical at 960.
- 960-composed screens (Menu, Connect, GameOver, PersonaSelect,
  Challenge, help overlays) center their 960 composition with a
  horizontal offset `(canvasWidth - 960) / 2`; `relayout()` repositions
  the screen's members.
- No screen adds vertical reflow; content stays 640 tall.

## Crisp text

- `App::buildView` keeps `ui::setRenderScale(canvas.scale)` current.
- New `client/src/ui/text.h`: a small scaled-text helper (wrapping
  `sf::Text`) that reads the active render scale and:
  - sets `characterSize = max(1, round(logicalSize * scale))`,
  - draws with object scale `1 / scale` so the logical footprint is
    unchanged,
  - reports logical bounds (local bounds divided by scale) so existing
    centering/truncation math keeps working in logical pixels.
- Default render scale is 1.0 (headless tests unchanged).
- Migrate every raw `sf::Text` site: widgets (Button, Label, Checkbox,
  TextField, MoveNavigator, PlayerCard), BoardView labels/piece
  fallback, avatars letter, and direct `sf::Text` in screens/helpers.
  After migration no file outside `ui/text.h` constructs `sf::Text`.

## Contracts kept

- `ui::strings` + `format` for any new labels (none expected); ASCII
  only.
- `theme.h` tokens only; token audit clean.
- High-contrast palette switching, Settings rebuild via `replaceScreen`,
  reduced motion, and `accessibility.ui_scale` window sizing unchanged.
- `App::toLocal` keeps using the live view.
- Screen graveyard, connection pump, and board-layout single-writer rule
  untouched.

## Tests

- New headless `canvas_layout_test`:
  - `canvasForWindow` for 960x640, 1805x1034 (wide, no letterbox),
    800x700 (narrow, floor 960), and scale math.
  - `composeBoardLayout` at wide width: panel width grows, all vertical
    rows equal the 960 values.
  - Hub/Settings pure layout helpers: base 960 matches current numbers,
    wider canvas uses the extra width.
  - Text scale math (raster character size + logical bounds mapping).
- Existing 1270 tests stay green; token audit clean.
- Offscreen probe verification at 1805x1034 (hub, settings, a board
  screen) and a resize check that state survives `relayout()`.
- Refresh `docs/screenshots/*.png` (and README references if needed)
  from the new build; capture program stays out of the repo.
- TODO.md: record adaptive canvas/crisp text done and screenshots
  refreshed; remaining 24.2 recomposition and 24.3 release stay open.
  No version bump in this change.

## Non-goals

- Approach B (reflowing the interface for larger UI scale / font zoom).
- Vertical adaptive layout or window taller/shorter logical aspect.
- Screen recomposition / new visual styling (24.2 restyle work).
- Server, protocol, engine, DB changes.
- New translations (no new user-facing strings).
