# RSS Reader: user guide

Back to the [app page](../README.md).

## Install

Settings > Apps. By hand: `sudo dpkg -i rss-reader_0.2.1_arm64.deb`.

## Pages

One pane at every screen size: a page fills the screen under the shared header (the title, the Esc button, the clock and
status strip; nothing else) and a grey line under it says what the page shows, or a short notice for 4 s. The secondary
actions of a row, or of the article being read, are in an **Options** dialog: hold the row (or the text) for 3 s (a bar
fills while you hold), or press **Ctrl+O** (the launcher's pointer navigation gives Ctrl+O on a held click).

| Page | What |
|---|---|
| Home | Favorites (the count of new articles in blue), Browse feeds, Saved articles (their count), Add a feed, Settings. Esc asks "Quit RSS Reader?" |
| Favorites | the Refresh bar ("Refresh all", or "Stop" while it runs; under it "Updating 3/6..." or "Updated 2 min ago"), then your feeds in your order: a blue dot and a bold name while a feed has unread articles, "N new", the topic (or, for a feed added by its address, its site) and the age of its newest article; a feed that could not be updated says why in amber. Options: Move up, Move down, Unpin (asked first), Mark all read, Refresh this feed, Details. With **Refresh when opening** (Settings) the page updates every feed as it opens (at most every 10 minutes); leaving the page or Stop cancels |
| Articles | a feed's articles, newest first: unread ones with the blue dot and a bright title, read ones grey; the age; "saved" in blue for a saved one. Options: Mark as read / unread, Save for offline / Remove from saved, Mark all read, Refresh this feed, Article info. A feed never fetched (just pinned or imported) is fetched when it opens |
| Reader | the article's title, the source and the date in the grey line, then its text: headings, paragraphs, lists, quotes, preformatted text, and its pictures where they stand (an article whose text has none shows the feed's own picture under the title); the article's link at the end. The column takes the whole width of the screen. Opening an article marks it read. The first six pictures of an article are downloaded (Download images = Always) and shown as thumbnails (the column's width, a third of the screen's height at most); until then, or when one cannot be shown, a tile with its description says why: Downloading..., Image unavailable, Too large to show, Format not supported, Images are off, Not loaded. A tap on a picture, or Enter, shows it full screen. Options: Text size (Small, Medium, Large), Save for offline / Remove from saved (asked first), Mark as unread, Article info |
| Full-screen picture | black, the picture fitted to the screen, no header; "Esc or tap to close · 1 / 2" at the bottom fades after 2 s and comes back with any key. Esc or a tap closes; Left / Right or a swipe show the previous / next picture of the article; no zoom. Works offline for a saved article |
| Browse feeds | the countries (International first, the languages of each), a country's topics, a topic's feeds with what they carry (full text or a summary) and the favorite toggle at the end: a blue dot when pinned, an empty ring when not; a tap on the selected feed pins or unpins it. The search field above the countries finds a feed by its name, its site or its topic in the whole catalog. Podcasts are not shown. The title follows the path ("Browse > France > Technology", shortened in the middle when it would reach Esc) |
| Saved articles | the articles saved for offline reading, newest saved first: the title, the feed, when it was saved, its size; a line at the bottom: "3 articles, 4.2 MB of 200 MB". The chevron opens the saved copy (text and pictures, without the network). Options: Remove from saved (asked first), Article info. Saving keeps the article and its pictures (2 MB each at most) until removed: a refresh of its feed or unpinning the feed does not touch it. Saving is refused when it would pass the storage cap: "Saved articles use 198 of 200 MB. Delete some or raise the limit in Settings." With Download images = Off only the text is saved, and the notice says so |
| Add a feed | an address (a site, `example.com`, or a feed's own address), Find feed (Enter): "Found: title · N articles" with Pin and Cancel, or why nothing was found: no network, timed out, not a web address, no feed on that page |
| Settings | Text size, Refresh when opening (On / Off), Download images (Always / Off: Off downloads nothing, pictures already kept still show), Clear image cache (its size), Storage used and Storage cap for saved articles (50, 100, 200 or 500 MB), Clear read history (asked first), Export favorites (to `~/rss-reader-favorites.opml`), Import favorites (an `.opml` file of your home folder: what is missing is added), About (version, catalog, launcher pin, data folder) |

Until the options were opened once, a grey line under the title of the reader and of the article lists says "Hold or press
Ctrl+O for options". Favorites: the second line of a feed is its topic and the age of its newest article ("Technology · 1 h";
"General" for a general feed, never its country), or for a feed added by its address its site ("korben.info · 1 h").

Rows show what a tap does (the [row kinds](../../../docs/APP-GUIDELINES.md#row-kinds-what-can-be-tapped)): a chevron opens
something or changes a value, a white dot acts right there, a grey value without a marker is a read-out. The blue dots are
states: unread (at the left of a row), pinned (the favorite toggle), the value in use in a pick list.

## Requirements

- A screen of at least 640x480 (`X-MinSize=640x480`; tested in the harness at 640x480, 800x480, 720x720, 1024x600 and
  1280x720) and a launcher with full-screen app support (`X-Fullscreen` in `.desktop` files). In PDA mode (portrait) a
  canvas of at least **480x640** (`X-Portrait=480x640`; tested at 480x800, 480x640 and 800x1280); a launcher before
  v0.8.8 never gives a portrait canvas.
- The packages `curl` and `ca-certificates` (dependencies of the package); the network to update the feeds (what was fetched
  stays readable offline).
- The launcher's fonts in `/usr/share/APPLaunch/share/font` (Montserrat; DejaVu Sans and Noto Sans CJK for accents and
  Japanese).
- x86-64 PCs: an amd64 package, `rss-reader_0.2.1_amd64.deb`, is in the amd64 registry
  ([amd64](../../../docs/HOSTING.md#amd64-x86-64-pcs)) for a PC running the launcher. It has had no board test on a PC yet.

## Files the app keeps

| Path | What |
|---|---|
| `~/.local/share/rss-reader/` (or `$RSSREADER_DATA`) | `subscriptions.json` (your favourites), `settings.json`, `cache/` (the articles of each feed), `read/` (what you read), `saved/` (saved articles with their pictures, under the storage cap); the formats are documented in `src/core/store.hpp` |
| `~/.cache/rss-reader/images/` (or `$RSSREADER_CACHE`) | the downloaded pictures, 50 MB at most (the least recently used go first); Settings > Clear image cache empties it ([docs/IMAGES.md](IMAGES.md)) |
| `~/rss-reader-favorites.opml` | written by Settings > Export favorites |

Reset: close the app and remove `~/.local/share/rss-reader` and `~/.cache/rss-reader`.

## Known limits (this version)

- Pictures: JPEG (baseline and progressive), PNG, GIF (the first frame only: GIFs do not move) and BMP, decoded by
  stb_image (see [docs/IMAGES.md](IMAGES.md)). WebP, SVG and AVIF show "Format not supported"; a JPEG over 16 MP
  (progressive: 8 MP) or a PNG, GIF or BMP over 4.2 MP shows "Too large to show"; a photo turned by its EXIF tag is shown
  as stored, not turned; at most six pictures per article, 2 MB each. No zoom in the full-screen view.
- Articles show what the feed carries: a feed that gives only a summary shows only the summary (and only its pictures).
- Article titles are one line in the lists in landscape, cut with dots (two lines in portrait).
- The lists and the key bridge are copies of Mesh Hop's (a shared one in `apps/_common` is a follow-up).
- No recorded board test: see [tests/BOARD-TESTS.md](../tests/BOARD-TESTS.md).
