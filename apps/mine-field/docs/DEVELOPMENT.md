# Mine Field: development

Code, design, build and test notes. [Back to the README](../README.md). Rules for every app: [APP-GUIDELINES](../../../docs/APP-GUIDELINES.md).

A native fullscreen app on the launcher's `cp0_lvgl` (like Klondike Solitaire), written from scratch.

## Screenshots

The Store shows the eight pictures of `screenshots/`, in file order. The Pi 4B board screenshot of the README
(`docs/screenshots/` at the repository root) is not in the Store. `01-deck-640x480.png` is the render of the 0.1.1
rebuild (the newer status strip).

## The engine (`src/core/`)

`board` (cells, flood fill with an explicit stack), `generator` (mine layouts, the fair search), `solver` (the logic
behind hints and fair boards), `game` (lifecycle, chord, loss and win, the clock, hints, the saved game, `prepare()` to lay
the mines on another thread), `stats`, `settings`, `store` (atomic files), `session` (what counts as a played game),
`view_layout` (the boards that fit a screen, the cell size, the hit test). No LVGL: `tests/` (85 000 checks).

## The UI (`src/ui/`)

| File | What |
|---|---|
| `minefield_app.{hpp,cpp}` | the game screen, input, clock, first-dig worker, win and loss sequences, result panel, test fixtures |
| `minefield_pages.cpp` | menu, difficulty, best times, statistics, settings |
| `board_view.{hpp,cpp}` | the board widget |
| `palette.hpp` | every colour, from the toolkit's tokens where there is one |
| `app_spec.cpp` | the `AppSpec` of the runners |

**Drawing.** One LVGL object draws the whole board in its draw event, only the cells in the area LVGL asks to redraw, with
rectangles, lines, triangles and a label for the digit; no object per cell. A 30 x 30 board as 900 objects would mean 900 styles,
layout passes and draw tasks on a Pi Zero 2 W for nothing. A change invalidates only the cells that changed (a one-byte code per
cell is compared with the last drawn); a win sweep redraws the board once per step. Hidden cells are raised tiles (lit top and left
edge), opened cells flat; digits 1 to 8 use a colour-blind-safe set (Okabe-Ito, lightened) and are always also the digit; a flag
is a triangle on a pole, a mine a disc with spikes, a wrong flag a flag with a cross, the dug mine's cell red.

## Build and test

```sh
wsl -e sh /mnt/c/CLAUDE/zero7/apps-minefield/apps/mine-field/build.sh host --strict   # unit tests, every scene at every size
wsl -e sh .../build.sh cross                      # arm64 into root/
wsl -e sh .../build.sh cross --arch amd64         # x86-64 into root.amd64/
python3 tools/make_registry.py --only mine-field --out <dir>   # the .deb packages
python3 apps/mine-field/tools/make_icon.py        # the icon
```

Scenes (`tests/scenes/`): the three levels at eight sizes and the dock at 7.41 and 8.5 px/mm (every scene checks that the board
lies inside its area: no `@OVERFLOW` label), first dig, modes, long press, chord (matching and not), hints (safe, mine, none, early,
Reduced), wins (sweep, static, rank, hinted, same board, new game), losses (animated, Reduced, close, try again), keys only, every
page, settings, new-game confirm, the preparing board, resume, the dropped saved game (another screen density, an old save), the
deck, the Pi 4B, the 4.3 inch DSI and the tablet (`ppmm`). Fixtures are environment variables read by the app only to build a
scene (`MINEFIELD_TEST_*`: data folder, seed, settings, fixed board sizes instead of the screen's, a setup script, a statistics
file, an old-version save, probes that a scene taps by name `@c3,4`, `@safe`, `@mine`, `@num`, `@flag`, `@new`). The harness's `hold TEXT MS`
presses and holds (long press). The board tests for the owner: [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md).
