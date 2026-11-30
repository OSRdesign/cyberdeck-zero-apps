# RSS Reader

Version 0.2.1, category Internet, package `rss-reader` (arm64, amd64). A reader of RSS and Atom text feeds, by touch or
keyboard: pin feeds from a bundled catalog or add a site by its address, then read full screen, also offline. It needs a
screen of at least **640x480** (portrait 480x640 in PDA mode), a launcher with full-screen app support, `curl` and a
network to update the feeds. No recorded board test.

## Screenshots

PC renders with fixture feeds (sample articles), not photographs of a panel.

| | |
|---|---|
| ![Favorites](../../docs/screenshots/rss-reader-favorites-640x480.png) Favorites, 640x480 | ![Article list, landscape](../../docs/screenshots/rss-reader-articles-640x480.png) Articles, 640x480 |
| ![Reader, landscape](../../docs/screenshots/rss-reader-reader-640x480.png) Reader with a picture, 640x480 | |
| ![Article list](screenshots/01-portrait-articles-480x800.png) Articles, 480x800 | ![Reader](screenshots/02-portrait-reader-800x1280.png) Reader, 800x1280 |

## Key features

* A catalog of about 260 feeds by country and topic, with search; or Add a feed by a site's address.
* Favorites with unread counts; refresh all or on opening.
* Reader with pictures and a full-screen picture view; **Save for offline** with a storage cap.
* OPML export and import. Text feeds only: no podcasts, no video, no fetching of web pages.

## Install

**Settings > Apps**, from this repository's source ([how](../../README.md#install-apps-from-this-repository-on-a-deck)).

## Keys and touch

| Function | Keys | Touch |
|---|---|---|
| Move in a list | Up / Down, Page Up / Page Down, Home / End | drag; a tap selects a row |
| Open / act | Enter or Right | a tap on the selected row |
| Back | Esc (or Left in a list) | the header's Esc button |
| Quit | Esc at Home, then Y (or Right, Enter) | the header's Esc at Home, then Quit |
| Options of a row or of the article | Ctrl+O | hold 3 s on the row or the text |
| Refresh all (Favorites) | Ctrl+R or F5 | the Refresh bar |
| Scroll an article | Up / Down, Page Up / Page Down, Space, Home / End; the wheel | drag |
| A picture of the article | a ring marks the picture nearest the middle of the screen (it moves as the text scrolls); Enter (or a pointer click) shows it full screen; Tab / Shift+Tab bring the next / previous picture to the middle | a tap on it |
| The full-screen picture | Left / Right the previous / next one, Esc closes, any other key shows the line again | a swipe; a tap closes |
| Previous / next article | Left / Right | Options, or back to the list |
| Type (search, an address) | the keyboard; letters at Browse start the search | a tap on the field: the launcher's on-screen keyboard while no keyboard is connected |
| A dialog | Left / Right (the choices), Up / Down (the rows), Enter, Esc | the arrows, the rows, the buttons |

The launcher's 3 s Esc hold ends any app.

## Known limits

* A feed that gives only a summary shows only the summary.
* WebP, SVG and AVIF pictures are not supported; at most six pictures per article.
* No recorded board test.
* The full list: [known limits](docs/USER-GUIDE.md#known-limits-this-version).

## Links

* [User guide](docs/USER-GUIDE.md): every page and option, requirements, files the app keeps, all known limits.
* [All screenshots](docs/SCREENSHOTS.md).
* [Pictures: decoders and measurements](docs/IMAGES.md).
* [Catalog sources](data/CATALOG-SOURCES.md).
* [Development](docs/DEVELOPMENT.md): internals, build and test.
* [Changes and status history](docs/CHANGELOG.md).
* [Board test protocol and records](tests/BOARD-TESTS.md).
* [All apps](../../README.md).

## Credits and licences

Our code: MIT, 2026 OSRdesign. The binary links the launcher's `cp0_lvgl` runtime and LVGL (MIT); the fonts are the
launcher's, read at run time (Montserrat and Noto Sans CJK: SIL OFL 1.1; DejaVu: the Bitstream Vera / DejaVu licence).
HTTP goes through the `curl` program (curl licence). Pictures are decoded by stb_image v2.30 (Sean Barrett and the stb contributors,
public domain or MIT at your choice; `third_party/stb`, one header compiled into the binary). The catalog lists the publishers' own feed addresses
([CATALOG-SOURCES.md](data/CATALOG-SOURCES.md)); the feeds' content belongs to their publishers and is only fetched and
shown on the device. Details in `root/usr/share/doc/rss-reader/copyright`.
