# Adaptive Canvas + Crisp Text Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Fill wide windows with an aspect-derived logical canvas (extra width goes to panels/hub/settings) and keep text crisp at any window zoom.

**Architecture:** A pure `canvas_layout.h` derives logical width (height fixed 640) and render scale from window pixels. `App` owns the live metrics, rebuilds the view, and calls a new `Screen::relayout()` on the current and stacked screens. Text uses a `ui::ScaledText` wrapper that rasterizes at physical scale and counter-scales, keeping logical bounds unchanged.

**Tech Stack:** C++17, SFML 3.1, GoogleTest.

**Spec:** `docs/superpowers/specs/2026-12-29-adaptive-canvas-design.md`

## Global Constraints

- Logical height is always 640; logical width = `max(960, 640 * pixelW / pixelH)`; no upper cap.
- Resize calls only `relayout()` (geometry); never rebuild or reset game/engine/network state.
- 960x640 geometry must remain pixel-identical unless the spec explicitly widens a region.
- `BoardLayout` stays the single board-panel writer; vertical rows are unchanged.
- All user-facing text stays ASCII and routed through `ui::strings`; no new strings expected.
- Paint only with `theme.h` tokens; token audit must stay clean; HC palette / reduced motion / i18n / `accessibility.ui_scale` behavior unchanged.
- Headless suite must stay green; no `RenderWindow`/`Texture`/font construction in ctest.
- Do not bump `kAppVersion`.

## Review Focus

- Window aspect below 1.5 (narrow/tall) or zero-sized resize event: must keep 960-wide letterboxed fallback, never divide by zero. Pinned by `CanvasLayout.ForWindow*` tests.
- Text centering/truncation at a non-1 render scale: logical bounds must match scale 1.0 so widgets do not drift. Pinned by `TextScale.*` math tests.
- Resize while a back-stack screen exists: returning with `goBack()` must show the re-laid-out screen. App dispatch covers current + stack; verified by code path and probe.
- Resize mid-game / mid-dialog: selection, premove, pending move, and engine/network state must survive because `relayout()` only moves widgets. Verified by probe and no state mutation in relayout paths.
- Very wide windows: board stays 600 px at (20,20), right panel absorbs the width, and pitch/rows stay aligned. Pinned by wide `BoardLayout` test and offscreen probe.

---

### Task 1: Canvas metrics + App relayout dispatch

**Files:**
- Create: `client/src/canvas_layout.h`
- Modify: `client/src/app.h`, `client/src/app.cpp`
- Test: `tests/client/canvas_layout_test.cpp`, `tests/CMakeLists.txt`

**Interfaces:**
- Produces: `chess::client::canvas::Metrics { float width, height, scale; }`, `forWindow(float,float)`, `SettingsColumns { float leftX, rightX, width; }`, `settingsColumns(float)`, `HubZones { float leftX, rightX; }`, `hubZones(float)`, `centeredX(float,float)`, `baseOffsetX(float)`.
- Produces: `Screen::relayout()` default no-op; `App::canvasWidth()`, `App::canvasHeight()`, `App::renderScale()`.

- [ ] Create branch `git checkout -b feature/adaptive-canvas`.
- [ ] Write failing tests in `tests/client/canvas_layout_test.cpp`:
  - `ForWindow`: (960,640)->{960,640,1}; (1805,1034)->width `640*1805/1034`, scale `1034/640`; (800,700)->width 960, scale `800/960`; (0,0)->{960,640,1}.
  - `SettingsColumns`: 960->{80,500,380}; 1280->{80,660,540}.
  - `HubZones`: 960->{40,480}; 1280->{40,800}.
  - `Centering`: `centeredX(1117.2147f, 620.f)` and `baseOffsetX` match `(w - element)/2` and `(w - 960)/2`.
  - Register the file in `tests/CMakeLists.txt` `add_executable(chess-tests ...)`.
- [ ] Run `cmake --build build --target chess-tests && ctest --test-dir build -R CanvasLayout`; expect failure (header missing).
- [ ] Implement `client/src/canvas_layout.h` header-only in `namespace chess::client::canvas`:
  - `forWindow`: if either pixel dimension <= 0 return `{960.f, 640.f, 1.f}`; `width = std::max(960.f, 640.f * pixelW / pixelH)`; `scale = std::min(pixelW / width, pixelH / 640.f)`; height 640.
  - `settingsColumns`: `width = (canvasWidth - 200.f) / 2.f`; leftX 80, rightX `leftX + width + 40`.
  - `hubZones`: leftX 40, rightX `std::max(480.f, canvasWidth - 40.f - 440.f)`.
  - `centeredX(container, element) = (container - element) / 2`; `baseOffsetX(w) = centeredX(w, 960.f)`.
- [ ] In `app.h`: add `virtual void relayout() {}` to `Screen`; add public `canvasWidth()`, `canvasHeight()`, `renderScale()`; add private `updateCanvas(unsigned,unsigned)` and `canvas::Metrics metrics_{960.f, 640.f, 1.f}`.
- [ ] In `app.cpp`: include `canvas_layout.h`; replace fit math in `buildView` with `metrics_` (view center `{width/2,640/2}`, size `{width,640}`, viewport offset from scale). `updateCanvas` computes metrics, calls `buildView`, and if logical width changed iterates `screen_` and every screen in `stack_` calling `relayout()`. Call `updateCanvas` from `applyUiScale` and from the `Resized` branch in `run()` (replacing direct `buildView`).
- [ ] Build and run `ctest --test-dir build -R CanvasLayout`; expect pass; then full `ctest --test-dir build`.
- [ ] Commit `feat: add adaptive canvas metrics and screen relayout hook`.

---

### Task 2: Scaled text helper + widget/board migration

**Files:**
- Create: `client/src/ui/text.h`
- Modify: `client/src/app.cpp`, `client/src/ui/fonts.h` (include only if needed)
- Modify: `client/src/widgets/button.cpp`, `label.cpp`, `checkbox.cpp`, `text_field.cpp`, `move_navigator.cpp`, `player_card.cpp`, `client/src/boardview.cpp`, `client/src/avatars.h`
- Test: `tests/client/canvas_layout_test.cpp` (add `TextScale` group)

**Interfaces:**
- Produces in `chess::client::ui`: `setRenderScale(float)`, `renderScale()`, `rasterSize(unsigned logical, float scale)`, `logicalBounds(sf::FloatRect pixelBounds, float scale)`, and `class ScaledText` (ctor `(const sf::Font&, const std::string&, unsigned)`; `setString`, `setCharacterSize`, `setFillColor`, `setStyle`, `setPosition`, `setOrigin`, `getLocalBounds`, `draw(sf::RenderTarget&) const`).
- ScaledText stores logical size/position/origin, syncs `sf::Text` lazily with `characterSize = rasterSize(logical, ui::renderScale())`, `scale = 1/scale`, `origin = logicalOrigin * scale`; `getLocalBounds()` divides raw local bounds by `renderScale()`; default render scale is 1.

- [ ] Add failing tests: `rasterSize(14,1.0f)==14`, `rasterSize(14,1.615625f)==23`, `rasterSize(8,1.0f)==8`, minimum 1; `logicalBounds({{0,0,23,40}}, 2.f)` equals `{{0,0,11.5,20}}`.
- [ ] Run `ctest --test-dir build -R CanvasLayout`; expect failure.
- [ ] Implement `client/src/ui/text.h` with the pure helpers, a global render-scale slot defaulting to 1.0, and `ScaledText` using mutable `sf::Text` synced in every getter/draw.
- [ ] In `app.cpp`, call `ui::setRenderScale(metrics_.scale)` inside `updateCanvas` (include `ui/text.h`).
- [ ] Replace every raw `sf::Text` in the listed widgets, `boardview.cpp`, and `avatars.h` with `ui::ScaledText`, preserving existing colors/positions/bounds math in logical units.
- [ ] Run `ctest --test-dir build -R CanvasLayout` and full `ctest --test-dir build`; verify `grep -rn "sf::Text" client/src/widgets client/src/boardview.cpp client/src/avatars.h` shows only `ScaledText`-related/comments or `ui/text.h` usage.
- [ ] Commit `feat: add scaled text helper and migrate widgets`.

---

### Task 3: Migrate remaining raw text in screens

**Files:**
- Modify: `client/src/screens/report_screen.cpp`, `local_game_screen.cpp`, `analysis_screen.cpp`, `daily_screen.cpp`, `game_screen.cpp`, `lesson_screen.cpp`, `lobby_screen.cpp`, `persona_select_screen.cpp`, `play_hub_screen.cpp`, `puzzle_screen.cpp`, `rush_screen.cpp`

**Interfaces:**
- Consumes `ui::ScaledText` from Task 2; no signature changes outside these translation units.

- [ ] Replace each `sf::Text x(font, str, size)` with `ui::ScaledText` and adapt `window.draw(x)` to `x.draw(window)`; leave non-text SFML types untouched.
- [ ] Run `grep -rn "sf::Text" client/src --include=*.cpp --include=*.h`; only `ui/text.h` (and comments/allocations of `sf::Texture`) may remain.
- [ ] Build and run full `ctest --test-dir build`; expect green.
- [ ] Commit `feat: migrate screen text to scaled text`.

---

### Task 4: Board screens adapt right panel width

**Files:**
- Modify: `client/src/screens/game_screen.{h,cpp}`, `local_game_screen.{h,cpp}`, `analysis_screen.{h,cpp}`, `report_screen.{h,cpp}`, `puzzle_screen.{h,cpp}`, `rush_screen.{h,cpp}` (if needed), `daily_screen.{h,cpp}`, `lesson_screen.{h,cpp}`
- Test: `tests/client/board_layout_test.cpp`

**Interfaces:**
- Consumes `App::canvasWidth()`, `Screen::relayout()`.
- Each board screen overrides `relayout()` to recompose `panelLayout_ = layout::composeBoardLayout(app_.canvasWidth(), 640.f, boardView_, opts)` (boardView stays constructed at base 960x640) and reposition its widgets from the shared layout helper.

- [ ] Add failing test `BoardLayout.PanelGrowsOnWideCanvas`: with width `W=1117.2147f`, compose `{true,false,true}`; expect `panelX==640`, `panelWidth==W-648`, `panelEdgeWidth==W-640`, moveList.size.x/actionRect gap equal to old values, and all vertical rows (`opponentNameY`, `moveHeaderY`, `actionRowY`, `chatSeparatorY`, `chatInput.position.y`, `chatInput.size.y`) equal to the 960 test values.
- [ ] Run `ctest --test-dir build -R BoardLayout`; expect failure.
- [ ] Update every board screen constructor to pass `app_.canvasWidth()` (and 640) into `composeBoardLayout`; keep `BoardView` at base constants; convert ctor widget placement that depends on panel width into an idempotent `layoutPanel()`/`relayout()` helper.
- [ ] Add/override `relayout()` on each board screen:
  - Game: recompose + `layoutPanel()` (existing), including spectator buttons (`nextGameBtn_`/`leaveBtn_`).
  - Local: extract ctor placements into `layoutPanel()`; relayout recomposes and calls it.
  - Analysis: recompose + `layoutPanel()` + `layoutIoRow()`.
  - Report: recompose + `layoutPanel()`.
  - Puzzle: add `layoutPanel()` computing header-area buttons/nav; Rush reuses/extends if it positions extra buttons.
  - DailyGame: extract action-row rects into helper; relayout recomposes and calls it.
  - Lesson: extract button pair placements into helper; relayout recomposes and calls it.
- [ ] Ensure no screen mutates game/selection/pending state inside `relayout()`.
- [ ] Run `ctest --test-dir build -R "BoardLayout|Layout"` and full suite.
- [ ] Commit `feat: adapt board screens to adaptive canvas panel`.

---

### Task 5: Hub and Settings use extra width

**Files:**
- Modify: `client/src/screens/play_hub_screen.{h,cpp}`, `client/src/screens/settings_screen.{h,cpp}`
- Test: `tests/client/canvas_layout_test.cpp` (already pins helpers in Task 1; add any missing assertions here)

**Interfaces:**
- Consumes `canvas::hubZones`, `canvas::settingsColumns`, `Screen::relayout()`.

- [ ] Hub: add `void layoutWidgets();` and `void relayout() override;`; move all button rect placement from ctor into `layoutWidgets()` using `const auto zones = canvas::hubZones(app_.canvasWidth())`; in draw use `zones.leftX`/`zones.rightX` for text headers/summary/persona bands; call `drawer_->relayout()` where drawer overlaps (or rely on App stack/current dispatch — drawer is a child, so call it explicitly from hub relayout).
- [ ] Settings: add `void relayout() override { layoutRows(); }`; in `layoutRows()` replace fixed `ColLX/ColLW/ColRX/ColRW` with `const auto cols = canvas::settingsColumns(app_.canvasWidth());` and update any fixed X references in draw candidates to `cols`.
- [ ] Verify 960 geometry unchanged (helpers pinned in Task 1), build, run full suite.
- [ ] Commit `feat: make hub and settings width-adaptive`.

---

### Task 6: Centered list panels

**Files:**
- Modify: `client/src/screens/leaderboard_screen.{h,cpp}`, `history_screen.{h,cpp}`, `friends_screen.{h,cpp}`, `profile_screen.{h,cpp}`, `daily_screen.{h,cpp}` (list screen part), `lobby_screen.{h,cpp}`

**Interfaces:**
- Consumes `canvas::centeredX(canvasWidth, panelWidth)` and `Screen::relayout()`.

- [ ] For each screen convert the anonymous-namespace `PanelX` constant into a member/derived `panelX_` computed as `canvas::centeredX(app_.canvasWidth(), PanelW)` (960: leaderboard/history/profile/daily 170, friends 140, lobby 40), add a layout helper that repositions backdrop `Panel`, labels, buttons, and rows from `panelX_`, and override `relayout()` to recompute + call it.
- [ ] Keep panel widths/heights and all vertical rows unchanged; row click rebuilds use the same `panelX_`.
- [ ] Build, run full suite.
- [ ] Commit `feat: center list screens on adaptive canvas`.

---

### Task 7: Centered 960 compositions + help overlays

**Files:**
- Modify: `client/src/screens/menu_screen.{h,cpp}`, `connect_screen.{h,cpp}`, `game_over_screen.{h,cpp}`, `persona_select_screen.{h,cpp}`, `challenge_screen.{h,cpp}`, `tournament_lobby_screen.{h,cpp}`, and help-overlay centering in `game_screen.cpp`, `local_game_screen.cpp`, `puzzle_screen.cpp`, `lesson_screen.cpp`

**Interfaces:**
- Consumes `canvas::baseOffsetX(canvasWidth)` / `canvas::centeredX` and `Screen::relayout()`.

- [ ] Menu: layoutButtons uses `app_.canvasWidth()` for the vstack area; add offset member `offsetX_ = canvas::baseOffsetX(app_.canvasWidth())` applied to title/hint/version/buttons; override `relayout()`.
- [ ] Connect: `layoutWidgets` adds `offsetX_` to `StartX`/`FieldX`/title/daily button/hint/status; add `relayout()`; keep standalone and embedded drawer behavior; hub relayout calls drawer relayout.
- [ ] GameOver: use `centeredX` for card/button rows in existing `layoutWidgets`; add `relayout()`.
- [ ] PersonaSelect: replace `CardX`/`BlurbX` constants with `offsetX_ + base values`; add `relayout()`, re-layout cards/buttons/blurbs.
- [ ] Challenge/TournamentLobby: offset existing 960 composition by `baseOffsetX`; add `relayout()` for buttons/labels/table/rows.
- [ ] Board-screen help overlays: replace `(App::WindowWidth - w)/2` math with current `app_.canvasWidth()` (drawn directly, no relayout needed).
- [ ] Build, run full suite; grep for remaining `App::WindowWidth`/`App::WindowHeight` in screens and confirm only intentional base constants remain.
- [ ] Commit `feat: center fixed compositions and overlays on adaptive canvas`.

---

### Task 8: Verify, refresh screenshots, record contracts, merge

**Files:**
- Modify: `docs/screenshots/*.png`, `TODO.md`, `AGENTS.md`

- [ ] Run full `ctest --test-dir build`; expect all tests green.
- [ ] Configure token audit (`cmake -S . -B build -DCHESS_TOKEN_AUDIT=ON` if needed) and `cmake --build build --target token-audit`; expect clean.
- [ ] Offscreen probe at forced 1805x1034 window: capture hub, settings, a board screen; inspect that side bands are gone, panels widened, text sharp, and resize/relayout preserves screen state.
- [ ] Refresh the 5 stale `docs/screenshots/*.png` (`menu`, `persona_select`, `play_hub`, `puzzle_rush`, `puzzles`) to 960x640; use only dev-only probe and keep probe out of repo.
- [ ] Update `TODO.md`: add/check adaptive canvas + crisp text item under phase 24 and mark stale screenshots refreshed; leave 24.2 recomposition and 24.3 release open. Add concise contract note to `AGENTS.md` (canvas metrics, `relayout()` discipline, `ui::ScaledText`).
- [ ] Commit docs/screenshots; merge `--no-ff` branch into `master`; push `master`.
