# Markdown Notes: screenshots

Back to the [app page](../README.md).

## Screenshots

From the headless harness (`build.sh ui`: the flows at 640x480, 800x480, 720x720 and 1280x800, a fixed clock and the
fixture vault of `tests/data`).

Portrait renders of the same harness (PDA mode, `portrait-keyboard.scene` and `portrait-band.scene`), **not photographs of the panel**:

| | |
|---|---|
| ![Portrait editor with the on-screen keyboard](../screenshots/01-portrait-editor-keyboard-480x800.png) 480x800 render, PDA mode (portrait, 4.3" DSI). Touch only: the editor above the on-screen keyboard (Esc, Tab, Ctrl, Alt, arrows) | ![Portrait editor with the handwriting band](../screenshots/02-portrait-editor-band-480x800.png) 480x800 render, PDA mode with Handwriting + keyboard (launcher v0.8.11): the band where the keyboard would be (Keyb, Tab, Ctrl, Alt, arrows, Enter over the writing boxes) |

| Page | What the shot shows (flow `screens` unless named) |
|---|---|
| Home | `01-home`: Open or create... (Ctrl+P), All notes (the count), Recent, Today's note (the date), New note, Settings |
| A folder | `02-all-notes`, `03-folder`: New note here, FOLDERS (notes in each), NOTES newest first ("edited 2 h ago") |
| Preview | `04-preview` (the mock-up's note: properties muted, headings, ticked and open boxes, links), `05-preview-ring` (Tab), `10`-`13-showcase` (bold, synthetic italic, strike, code, nested and numbered lists, quotes, a rule, accents and CJK) |
| Markdown help | flow `help`: `01-help-top`, `02-help-lists`, `03-help-links`, `04-help-keys`, `06-help-large` (Text size Large) |
| Options of a note | `06b-preview-hold-cue` (holding: the bar fills), `06c-preview-options`, `08-editor-options` (each action with its Ctrl key) |
| Editor | `07-editor` (the whole body is the text); `09-note-info`; flow `create` `03-typing` (the dot of an unsaved note) |
| Open or create | `15-open`: 'Create "mesh ant"' first, then the matches with their folder |
| New note | `16-new-note`, `17-new-note-refused` (a refused name says why) |
| Settings | `18-settings`, `19-text-size` |
| On-screen keyboard | flow `osk`: New note, the editor above the keyboard, its options by a hold (`05c`), Open or create (only the field); flow `osklate`: the keyboard going away while each field is open, Settings > On-screen keyboard (`04`-`06`) |
| Dialogs | flow `conflict` `01-conflict` (Changed on disk), flow `delete` `01-hold-cue` and `03-confirm`, flow `links` `04-web-address` |
