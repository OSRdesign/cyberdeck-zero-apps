# RSS Reader: development notes

Back to the [app page](../README.md).

## Background and status

A text-feed reader for the CyberdeckZero handheld: pin your favourite news, tech and science feeds from a bundled catalog
(country or International, then topic, then feed), or add any site by its address (its feed is found for you), then read
the articles full screen, by touch or by keyboard, on any screen from 640x480 up. Text feeds only (no podcasts, no video);
feed content only: the app fetches the feeds, never the web pages behind them (the `Article::body_html()` seam is where a
page fetcher would plug in). A native app (kind A of the [guidelines](../../../docs/APP-GUIDELINES.md)): its own screens,
lists and forms on the launcher's `cp0_lvgl`.

**Status: phase 3 of 3**, published. Phase 1: the core library (feeds, catalog, store, refresh,
OPML). Phase 2: the app, every page and a minimal reader. Phase 3 (this version): the images in the reader, the full-screen
image, Save for offline and the Saved articles page.

## Layout of the source

| Path | What |
|---|---|
| `src/core/` | plain C++17, namespace `rssreader`, no LVGL: the XML and feed parsers (RSS 2.0 / 0.9x, RDF, Atom), HTML to text blocks, feed discovery, HTTP through the `curl` command, the catalog, the store, the refresh, OPML (phase 1; see the headers) |
| `src/ui/` | namespace `rssui`: `ui_logic` (the rows' texts, the rules of the dialogs, the 3 s hold, the title that fits, which pictures an article shows; no LVGL), `keys` and `key_bridge` (the keys), `jobs` (the worker threads), `row_list` (the virtual list), `image_codecs.c` and `image_decode` (stb_image, `third_party/stb`, off the UI thread, scaled to the thumbnail), `rss_app*` and `page_*` (the pages; `page_viewer` the full-screen picture), `app_spec` (the `cdk::AppSpec`, minimum 640x480) |
| `data/catalog.json` | 269 feeds (see `data/CATALOG-SOURCES.md`); the package installs a copy in `/usr/share/APPLaunch/share/rss-reader/` |
| `tests/unit/` | host tests of the core (about 10000 checks, with the image headers, the image cache and the read marks made during a refresh), of the UI logic and the package files (`ui_tests.cpp`, about 520), and of the decoding (`img_tests.cpp`: `rss-reader-imgtest`, with LVGL, a mutation test of the decoders; `--bench` measures one picture) |
| `tests/flows/` | the scripted runner (`rss-reader-script`: a fake network answering from `tests/data/ui` by `routes.txt`, pictures in `tests/data/ui/img`, a fixed clock, a seeded store) and thirteen flows |
| `tests/scenes/` | scenes of the shared headless harness (Home, Browse, Add a feed with the on-screen keyboard, Settings, the quit question, the notice under 640x480, a start without the launcher; `portrait.scene` and `portrait-band.scene`: PDA mode at 480x800, 480x640, 800x1280, by touch, with the on-screen keyboard and the handwriting band) |
| `tools/fetch_smoke.cpp` | optional: fetches three real feeds with the real curl client (not part of the tests) |
| `tools/make_img_fixtures.py` | makes the picture fixtures and the large pictures of the measurements (Python with Pillow; not part of the tests) |
| `docs/IMAGES.md` | the decoders of the pinned launcher, what the app uses, the memory and time measured |

## Build and test

In WSL, from Windows (the launcher checkout and its build tree as for every app: see `apps/_common/build_app.sh -h`):

```
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/rss-reader/build.sh all --strict   # the arm64 binary and the host build
wsl -e sh .../apps/rss-reader/build.sh test      # unit tests only (core + UI logic)
wsl -e sh .../apps/rss-reader/build.sh asan      # the same under AddressSanitizer + UBSan
wsl -e sh .../apps/rss-reader/build.sh sim       # the thirteen flows against the fake network at 640x480 (or: sim 800x480)
wsl -e sh .../apps/rss-reader/build.sh ui        # the flows at the five sizes (about 3 minutes, the sizes side by side)
wsl -e sh .../apps/rss-reader/build.sh uip       # the flows at the PDA mode's portrait canvases (480x800, 480x640, 800x1280)
python tools/make_registry.py --only rss-reader --out <a folder outside packages/>   # the .deb
```

`cross` writes `root/usr/share/APPLaunch/bin/rss-reader`, the catalog copy and `root/usr/share/doc/rss-reader/build-info`;
`--strict` stops when the launcher is not the pinned one (`apps/_common/LAUNCHER_REF`). The unit tests need `g++`,
`python3` and `curl` (the curl client is exercised against a throw-away HTTP server on 127.0.0.1; no internet is used). The
board protocol is [tests/BOARD-TESTS.md](../tests/BOARD-TESTS.md).
