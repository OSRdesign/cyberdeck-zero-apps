# Markdown Notes: changes and status history

Back to the [app page](../README.md).

## Changes

- 0.2.1: Rebuilt for the new launcher strip (SSH indicator slot); no other change.
- 0.2.0: portrait layout for PDA mode (`X-Portrait=480x640`, see [Portrait](USER-GUIDE.md#portrait-pda-mode)): the pages upright at
  480x800, 480x640 and 800x1280, the editor above the keyboard or the handwriting band; no change at any landscape size.
- 0.1.2: Markdown help (Ctrl+H, or the options box of the preview and the editor): what to type and how it
  looks, what is not supported yet, the keys; read only, drawn by the preview at the chosen text size; Esc returns to
  the note as it was. (Not done: inserting an example at the editor's cursor from the help.)
- 0.1.1 (draft): no bars (owner decision): the preview and the editor take the whole page; a 3 s hold on the note
  (or Ctrl+O) opens its options box, every action with its Ctrl key (new: Ctrl+I note info, Ctrl+Del delete); the line
  under the title says how ("Hold 3 s: options" / "Ctrl+O: options"); a tap places the editor's cursor, a hold never
  does. The tile says "Notes" (one line) and the icon keeps its lower third free (a label wrapped onto two lines
  covered it). The key hint line of Home and the folders sits under a hairline, below the list.
  The on-screen keyboard. A tap on a field (the editor's text, Open or create, New note) always asks for
  the keyboard again, and a request the keyboard service no longer holds is made again; the shared rule still decides
  (never shown by hand). Settings > On-screen keyboard says what the rule says now and why ("allowed: no", "Bluetooth
  keyboard asleep 8 min more": a Bluetooth keyboard that went away counts as asleep for 10 minutes, for every app).
  Typed text is put into the editor once per frame (a slow board falls behind less in a large note). Tests: the flow
  `osklate` (a keyboard going away and coming back while each field is open, through the real policy).
- 0.1.0 (draft, slice N1): the vault, Home, folders, Recent, Open or create, New note, Today's note, the preview
  (headings, emphasis, lists, quotes, code, task boxes, links, properties), the editor (autosave, the changed-on-disk
  question, Ctrl shortcuts, More), delete to `.trash`, Settings; unit tests, scenes, flows.
