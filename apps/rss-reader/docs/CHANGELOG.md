# RSS Reader: changes and status history

Back to the [app page](../README.md).

## Changes

- 0.2.1: Rebuilt for the new launcher strip (SSH indicator slot); no other change.
- 0.2.0: portrait (PDA mode, `X-Portrait=480x640`): upright on 480x800, 480x640 and 800x1280; article titles over two
  lines, Find feed under the address field, the Browse hint shortened where it would be cut; landscape unchanged.
- 0.1.3: rebuilt against launcher v0.8.5: battery in the header, Wi-Fi interface lookup, status feed; no other change.
- 0.1.2: rebuilt on launcher v0.8.1 (2b1a070), no behaviour change intended; the toolkit changed under it: upstream decoupling, time zone/Settings work, x86 port; nothing the app uses was removed.
- 0.1.1: multitasking, `X-Background=freeze` (APP-CONTRACT section 13 of the launcher; [guidelines](../../../docs/APP-GUIDELINES.md#multitasking-hidden-and-shown-again-x-background)): under a launcher with multitasking on, Super, Alt+Tab or
  three fingers held leave the reader open in the background, stopped; a refresh in flight waits with it (its curl is
  stopped too) and goes on, or fails and is retried at the next refresh. An older launcher: as before.
- 0.1.0 (phase 3): the pictures in the reader (downloaded on worker threads into a 50 MB image cache, decoded off the UI
  thread, placeholders that say why), the full-screen picture, Save for offline with the pictures and the Saved articles
  page (sizes, the use of the cap, remove, info), Settings > Clear image cache; the first-run hint; the Favorites' second
  line is the topic (or the site); a hairline under the lists' top; read marks made during a refresh are kept by the store.
- 0.1.0 (phase 2): the app: Home, Favorites with the background refresh, the article list, a minimal reader, Browse with
  the search, Add a feed, Settings with OPML export and import, the saved-articles list; options by a 3 s hold or Ctrl+O.
- phase 1: the core library, the catalog and their host tests.

## What changed in 0.2.0

* **Portrait (PDA mode).** The app declares `X-Portrait=480x640`: on a launcher in PDA mode (v0.8.8 and later;
  Settings > Screen > PDA mode from v0.8.9) it runs **upright** on the portrait screen (480x800, 480x640, the 800x1280
  tablet) instead of turned by a quarter. The layout is chosen from the canvas shape (taller than wide), never from a
  named size; every landscape size renders as in 0.1.3.
  * Every page is the same column in the screen's width (the narrow header of the toolkit on the 480 px wide screens:
    the last part of the path as the title). Rows keep the row rule (a chevron, or a grey information / action dot at
    the right) and at least 7 mm; the reader's text is the chosen size, wrapped to the width, no sideways scrolling.
  * **Article titles** (the article list and Saved articles) wrap over two lines when one line cuts them (in
    landscape they are one line, cut with dots); the second line ends with dots.
  * **Add a feed**: the address field takes the whole width and *Find feed* sits under it (beside it in landscape), so a
    long address shows more of itself; the answer and Pin / Cancel follow.
  * **Browse**: the line under the header drops the topic (the header names it) when the hint would be cut.
  * The on-screen keyboard (and the handwriting band of launcher v0.8.11, touch only) works as in landscape: the
    pages end above it (the search with 2-3 rows visible at 480x640).
  * 800x1280: the same column (up to 960 px wide), about 69 text characters per line in the reader.
* A canvas smaller than 480x640 in portrait gets the notice "needs a screen of at least 480x640"; landscape unchanged.
* Tests: the scripted flows run at the portrait canvases too (`build.sh uip`); a flow line starting with `!WxH` is left
  out at that size (the two image-viewer checks that need a picture larger than the screen, at 800x1280).
