# Klondike Solitaire: user guide

How the app behaves in detail. [Back to the README](../README.md).

## What it does

- **Table.** Seven columns, stock, waste and four foundations on a felt (green, blue or burgundy), cards drawn by the app
  from vector shapes (no image files): big index corners, pips, a Jack's sword, a Queen's tiara, a King's crown, two
  backs (blue lattice, red rosette), empty-pile marks (A for a foundation, K for a column, a turn-again arrow for the
  stock). A four-colour deck option (clubs green, diamonds blue) helps tell the suits apart.
- **Touch.** Tap the stock to draw (and to turn the waste over again). **Drag** a card or a run: it follows the finger
  lifted with a shadow; dropped near a pile that takes it, it snaps there (the nearest legal pile within one card width
  wins), anywhere else it flies back. Or **tap a card** (a blue frame marks it) and **tap where it goes**. **Double-tap**
  a card to send it to its foundation. The safe moves to the foundations play themselves when the setting is on and undo
  together with the move that led to them.
- **Keys.** Arrows move a cyan cursor over the piles and the cards of a column; Enter or Space picks up the card (the run
  from it) or draws from the stock, then puts it down on the pile under the cursor; Enter on the picked card sends it to
  its foundation. **U** undo, **R** redo, **H** hint, **N** new game, **A** auto-finish, **M** or **Ctrl+O** the menu.
  Esc drops a pick, then (like the header's Esc button) goes up one level; a short Esc at the table ends the app (the
  game is saved). A mouse or trackpad acts as a finger.
- **Bar.** Undo and Redo are always there; the third button is Hint, and turns into **Auto** when every card is face up
  and the stock can be played out without a recycle; the fourth opens the **Menu**. The line over the cards shows Score
  (not with scoring None), Bank (Vegas), Time (timed Standard), Moves and the deal number ("Winnable 123" for a winnable
  deal). A hint frames the source and the destination in amber; a banner (never blocking, taps pass through it) tells
  "No more useful moves" when the engine proves the game is lost (checked by a helper process), or other short
  notices.
- **Menu.** New game (random deal), New game by deal number (a number field of the toolkit: the on-screen keyboard, or
  the PDA handwriting band, shows by the shared rule; [selection and paste](#the-deal-number-field)), Winnable deals on / off, Restart this deal, Undo, Redo, Hint,
  Settings, Statistics, Help and rules.
- **Settings.** Rules (kept for the *next* game, shown in amber while they differ from the game in progress): draw 1 / 3;
  passes unlimited / 3 / 1; scoring Standard / Vegas / None; timed; auto-move to foundation; foundation back to column;
  empty column takes a King / any card. Look (at once): left-handed, four-colour deck, felt, card back, animation On /
  Reduced / Off. Leaving Settings with changed rules: an untouched deal is dealt again with them, a game in progress
  asks first (Later / New game, which counts the old game as a lost one); a rule never changes a game in progress.
- **Statistics.** Pick the variation (draw, passes, scoring); played, won, win rate, best score, best time, fewest moves,
  current and best streak, total time, the Vegas bank; reset this variation or all (asked first).
- **What counts.** Leaving a game after a move that was not taken back (new game, restart, new rules, deal by number)
  counts as a lost game of its variation; an untouched deal costs nothing; a win records score, time and moves and ends
  the saved game. The clock starts with the first move, runs only while the table is in front (not in a menu, a dialog,
  hidden by the launcher; a frozen app's long gap is dropped) and stops at the win.
- **Resume.** The game is saved after every move (and every 20 s of play, when hidden and on exit); the next start
  resumes it ("Game resumed"). With no saved game a fresh random deal starts. There is no "continue / new game" screen.
- **Winnable deals.** With the menu switch on, a new random game (or a typed number) asks the solver for the first
  provably winnable deal of that number; the search runs in a helper process and the old table stays usable meanwhile.
  If nothing is found in 45 s (or at all) the plain numbered deal is played and a notice says so.
- **Animation.** On: cards glide (190 ms), Reduced: 80 ms, Off: they jump. Drag release, undo and the auto-finish follow it.

### The Deal number field

The app's only text field (menu > New game by deal number). It opens empty, takes digits only, nine at most.

| Do | With |
| --- | --- |
| Deal | Enter, or **Deal** |
| Select | Shift + Left / Right / Home / End; by touch: a double tap on the number |
| Select all | Ctrl+A (a keyboard, or Ctrl then a written A in the handwriting band); by touch: the bubble |
| Copy, Cut | Ctrl+C or Ctrl+Insert, Ctrl+X or Shift+Delete; by touch: the bubble (Copy with nothing selected takes the whole number) |
| Paste | Ctrl+V or Shift+Insert; by touch: tap in the field, tap the small handle under the caret, **Paste** |

Typing, Backspace, Delete or Paste replace the selection. The on-screen number pad has no letter keys, so with it alone
selection and paste are by touch. A paste **keeps the digits only and the first nine of them** ("Deal 1,234" pastes as
1234; digits of several numbers in one text run together), so read the field before Deal. Copy, Cut and Paste use the
launcher's clipboard (launcher 0.10.12 or later; on an older one they do nothing), which forgets its text after 10
minutes. While the box is open the game's own keys (U, R, H, N, M, A, Ctrl+O) do nothing.

### Scoring

The table lives in one place, `rules.hpp` (`namespace score`):

| Standard | Points |
|---|---|
| waste to tableau | +5 |
| waste to foundation | +10 |
| tableau to foundation | +10 |
| turn over a tableau card | +5 |
| foundation to tableau | -15 |
| recycle the waste, draw 1 | -100 (the score never goes under 0) |
| recycle the waste, draw 3 | 0 |
| tableau to tableau, draw | 0 |
| timed game: every 10 s of play | -2 |
| timed game: won after more than 30 s | + 700 000 / seconds |
| undo | the score from before the undone move comes back |

**Vegas:** the game costs 52 at the deal and pays 5 per card on the foundations, so its score is always
-52 + 5 x (cards on the foundations): undoing, or taking a card back from a foundation (-5), cannot earn anything. Each
finished game adds its score to the variation's bank, which carries over from game to game. **None:** always 0.

## Files the app keeps

| Path | What |
|---|---|
| `~/.local/share/klondike-solitaire/stats.json` (or `$KLONDIKE_DATA`, `$XDG_DATA_HOME/klondike-solitaire`) | the statistics per variation |
| `~/.local/share/klondike-solitaire/game.json` | the game in progress (rules, deal, start position, every move, the redo list, time, moves counter), to resume it |
| `~/.config/klondike-solitaire/settings.json` (or `$XDG_CONFIG_HOME/klondike-solitaire`) | the rules for the next deal |
| `~/.config/klondike-solitaire/ui.json` | the look: left-handed, four-colour deck, felt, card back, animation, winnable deals |

Every file is written through a temporary file, fsynced and renamed, so a power cut keeps the last complete one. A file
that does not read back (cut, edited, from a newer version, a saved game that does not replay move by move) is renamed
`<name>.bad` and that part starts afresh. To reset everything, remove the two folders.

## Multitasking

`X-Background=freeze`: a card game has nothing to do while hidden. The game clock is the UI's: it adds only the time
the game was in front (`Game::add_time`), so a pause does not count.

## Requirements

A screen of at least 640x480 (`X-MinSize=640x480`), a launcher with full-screen app support. Packages: `libfreetype6,
libinput10, libxkbcommon0` (as every native app). No network, no special hardware or group. Built against launcher
`a19b03ee`; Copy, Cut and Paste in the Deal number field need a launcher with the clipboard (0.10.12 or later).

## Known limits

- Real touch feel, drag smoothness, the cascade's frame rate and the helper's times were checked by hand on a Pi 4B only; on a
  Pi 3A+ / Zero 2 W they are not measured yet (`tests/BOARD-TESTS.md`); the cascade's cost is measured on the PC only and
  extrapolated.
- The solver's times on the boards are an estimate from the PC ([development notes](DEVELOPMENT.md#solver)) until measured with the bench.
- The hint knows the order of the stock (as a player who remembers earlier passes); it never looks at face-down
  tableau cards. The solver looks at every card.
