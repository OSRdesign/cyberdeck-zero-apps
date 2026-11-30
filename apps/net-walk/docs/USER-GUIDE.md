# Net Walk: user guide

How the app behaves in detail. [Back to the README](../README.md).

## What it does

- **The board.** Tiles of four kinds, each with a fixed type: a computer (one cable end), a straight, a corner and a T. The server
  is in the middle and is a T or a cross. Playing only turns tiles; no tile ever changes type.
- **Power flows live.** From the server through every cable end that the next tile answers: reached cables are green and reached
  computers light up (blue to lime), the rest stay dark grey.
- **The win** is a property of the board state, not a comparison with a stored solution: every tile is reached by the power (so every
  computer is connected and every tile is used) and no cable end points at nothing or at a tile that does not answer it. Loops are
  allowed, so any valid wiring wins, not only the one the generator started from. A short flash of the cables, then the "Network up!"
  window with the moves and the time, and OK for the next board.
- **Sizes.** Easy 5 x 5, Normal 7 x 7, Hard 9 x 9, Expert 9 x 9 with wrap (the edges meet: a cable off the right edge comes in at the
  left; the frame is dashed). The app opens on the size you played last.
- **Moves, time, best.** Moves counts every quarter turn that changes a tile (a locked tile does not turn; a cross turns into itself
  and is not counted). The clock starts with the first move and stops at the win. The panel shows the best moves of the size; the
  Scores window shows the best moves and the best time of each size (the two records are independent).
- **Padlock.** A tile you are sure of can be locked: it does not turn until unlocked.
- **Generator.** A seeded random spanning tree grown from the server (growing-tree: the newest cell or a random one, with a bias against
  long straight runs; the server has three or four cables, any other tile at most three) gives the solved orientation of every tile,
  which the game keeps (for a later hint). Then every tile is turned by 0 to 3 quarter turns (rotation only) and the board is
  scrambled again if it happens to be a win already.

### Touch and keys

| Action | Touch | Keys |
|---|---|---|
| Turn clockwise | tap the tile | Enter or Space on the ring |
| Turn counter-clockwise | press the tile 0.35 s or more, then let go | C |
| Padlock | hold the tile 0.6 s | L |
| Move the ring | | arrow keys |
| New game | New game button | N |
| Size, Scores | the buttons | |
| Close a window | OK, Cancel | Esc |
| Leave | the header's Esc button | Esc on the board (the header's Esc button does the same: it closes an open window first) |

A finger that moves more than a few pixels is a drag and does nothing. In the Size list a tap acts at once, and arrows move
a highlight, Enter acts. Right and middle mouse buttons are **not** bound: the toolkit's pointer path carries only the left button;
the long press and the hold (and C and L) do the same.

### Row markers

The Size window follows the launcher's row-marker rule: every row, which does something, carries a dot (a white dot in a grey
ring while idle); the current size has a check. The Scores window is information only: its values are grey and its rows carry no
marker. (There is no menu any more: New game, Size and Scores are buttons, Quit is the header's Esc.)

## Files the app keeps

`$NETWALK_DATA`, else `$XDG_DATA_HOME/net-walk`, else `~/.local/share/net-walk`: `scores.json`
(`{"version":1,"last":"normal","best":{"easy":{"moves":12,"seconds":31}, ...}}`, 0 = no score yet). A game in progress is not saved.

## Multitasking

`X-Background=freeze`: hidden, the app is stopped; the board and the clock are kept in memory and the clock does not count the time
it was frozen (a gap of more than a second between two clock ticks is dropped).

## Requirements

A screen of at least 480x320 (portrait 480x640 in PDA mode). Touch or keyboard. No network, no sound.

In PDA mode on a panel whose portrait canvas is smaller than 480x640 (a 480x320 panel gives 320x480), Net Walk is not
shown upright: the launcher runs it turned, on the 480x320 landscape canvas (`X-Portrait=480x640`, `X-MinSize=480x320`).

## Known limits

- Right and middle mouse clicks are not bound (see [Touch and keys](#touch-and-keys)). A mouse works as a finger.
- No sound, no hint button yet (the solved orientation of every tile is kept for one).
- A game in progress is not saved; a new game (button, N) starts at once without asking.
- The tile size is what the body allows: at 480x320 a 9 x 9 tile is 28 px.
