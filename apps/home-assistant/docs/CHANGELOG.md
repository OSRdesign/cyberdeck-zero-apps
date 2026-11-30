# Home Assistant: changes and status history

Back to the [app page](../README.md).

## Changes

- 0.3.1 (published 2026-11-30): built at the launcher pin `a19b03ee` (the shared text field's selection and clipboard;
  a selection or caret handle lets a tap through to a widget under it, and a bubble button does not run when the finger
  is lifted off it).
  The Server address field gets selection (Shift+arrows, Home, End, double tap), Ctrl+A, Copy, Cut and Paste (keys, or a
  handle and bubble after a tap with a finger in the field). No change in the app's own code beyond the version number.
  Copy, Cut and Paste need a launcher with the clipboard (0.10.12 or later). Never tested on a board.
- 0.3.0 (published 2026-11-02, the first published version): study 053 P2: your stored dashboard drawn natively, its views as the first tabs (titles or icons): masonry
  columns by millimetres, `entities` cards (rows with icons, names, state words or switches, sections, dividers, the
  header toggle, `tap_action`), `sensor` cards (the value and a line of its history), `weather-forecast` cards (now and
  five days), any other card greyed "Not supported on this screen"; the subscription follows the view shown; Settings >
  Dashboard (Automatic, a dashboard, Off); the dashboard cached for a start offline (`dashboard.json`).
- 0.2.0 (draft): study 053 P1: the dashboard of tiles (Favourites, a tab per area, All), Material Design Icons with Home
  Assistant's icon rules (`frontend/get_icons`), its state colours, the icon acts and the name opens the page, a slider
  row for dimmable lights, the keyboard's 2-D focus (Enter acts, Ctrl+O opens, Page Up / Down switch views), the entity
  page's new top and action row, the layout cached for a start offline (`layout.json`), errors in a box at the bottom.
- 0.1.0 (draft): phase 1 of design 052a: QR pairing, Home (favourites, rooms), rooms with a keyboard filter, toggles, scenes,
  scripts, sensors, the light's brightness, locks and garage covers with a confirmation, covers' Open / Close, favourites,
  Sign out with revoke, connection states with back-off and greyed values.
