# Reticulum: development notes

Back to the [app page](../README.md).

## Background

Contacts, messages, connections, status and settings for the [Reticulum](https://reticulum.network) network, as a full-screen
app with its own tile, **plus the background service it needs** (one package, `reticulum` 0.3.7, published: its `.deb` files are in `packages/` and its
entries in both registries). You keep a list of contacts (a name and an
address), write direct messages to them and see whether each one was delivered; the app also switches the ways your deck can
reach others on and off (Wi-Fi / LAN, the internet, a LoRa radio (RNode), and more kinds), shows who was heard, and keeps a few
settings. **Every connection starts off and nothing is sent until you switch one on and allow it to send, and then only what you
send yourself** (Wi-Fi / LAN has no listen-only state: it announces itself to the network from the moment it is on, so it is on, and may send, or off): a message with Send, a message again with Retry, your name and address with the confirmed Announce myself.
Nothing is sent by itself, no announcement is automatic. The screens use plain words (address, connection, contact, heard
recently): none of the network's own vocabulary is on them.

Phase P2 (this version) adds the screens for what the service has had since 0.3.0-bridge: Messages, Contacts, Heard recently, My
address, Announce myself and the new-message alerts ([docs/dev/reticulum-bridge.md](../../../docs/dev/reticulum-bridge.md) section
10). Direct messages only: no groups, no relay servers in the screens.

Kind of app: **A, a native `cp0_lvgl` app** (the default of the [guidelines](../../../docs/APP-GUIDELINES.md)): its own pages,
forms and lists, touch and keyboard, the launcher's widgets and status strip. It talks to the service over a Unix socket;
the service is a small Python program (our own code on the public API of RNS and LXMF, bundled unmodified) that the app
starts when it opens.

## Build and test

```sh
sh apps/reticulum/build.sh host            # WSL: harness, unit tests, scenes (tests/scenes), then the fake-bridge scenes
sh apps/reticulum/build.sh cross           # the arm64 binary into root/;  cross --arch amd64 -> root.amd64/
sh apps/reticulum/bridge/tests/run_tests.sh   # the service's own tests (PC): about 140
sh apps/reticulum/tests/run_real_chat.sh   # phase P2: the app on one of two REAL bridges (about 7 minutes): add a contact, receive, send, an offline contact fails, Retry by hand, delete
sh apps/reticulum/build.sh check           # the vendored tree equals what `vendor` writes
python tools/make_registry.py --only reticulum --arch arm64 --out C:/somewhere/outside/packages   # and --arch amd64
```

Build the packages with **Windows Python** (file modes). Tests, the fake bridge, the fake `systemctl`, the request checks
(nothing may allow sending unless a scene says so) and what each scene covers: [`tests/README.md`](../tests/README.md).
The board protocol: [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md). The service: [docs/dev/reticulum-bridge.md](../../../docs/dev/reticulum-bridge.md).
Test hooks (never set on a deck): `RETICULUM_BRIDGE_RUN` (the socket folder; `{canvas}` becomes the harness size) and
`RETICULUM_SYSTEMCTL` (the program run instead of `systemctl`).

## Outside text and fonts

Names, messages and the service's words can be in any script. `src/ui/ret_fonts.*` gives the toolkit's own faces
(`cp0_fonts()`: lists, dialogs, text fields) the launcher's fallback chain (DejaVu Sans, then Noto Sans CJK, else PuHuiTi:
the chain RSS Reader, Markdown Notes and Vinyl use), and the labels the toolkit draws with the builtin Montserrat (the header
title, the status line, hints) a copy of that face with the chain behind it. The page title is made by a title factory
that calls the toolkit's `add_title` and only adds the fallback. No font is in the package. Scene `cjk` (fake bridge scenario
`cjk`) shows it at every size.

## Design QA

`sh apps/reticulum/tests/run_scenes.sh --qa` renders the QA set (see [tests/README.md](../tests/README.md)). Where a row has no
room for a label and its value, the app shortens the state first (`App::fit_state`), clips typed text with dots
(`App::fit_value`) and never cuts the label of an approved word.

