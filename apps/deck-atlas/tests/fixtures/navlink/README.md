# NavLink vectors

`navlink-vectors.json` is a copy, unchanged, of `docs/navlink-vectors.json` of the T114 firmware repository (MIT, OSRdesign), as of
**firmware v0.11.0** (commit 8aa4656, NavLink v1 and v1.1; sha256 76471eb1...837b). It holds the exact bytes, framed (`c0 ... 00`)
and unframed, of requests and of the responses the firmware's own code produced for them: HELLO, WP_PUT, WP_LIST, the v1.1 WP_PUT2
and WP_LIST2, and the error statuses, each with the fields the reference Python codec decodes from it.

`tests/test_navlink_codec.cpp` replays every entry against `src/core/navlink_codec.*`: the request and response frames are
re-encoded and parsed byte for byte (whole, one byte at a time, and in odd pieces), the decoded fields are compared, and the
request payloads of the five waypoint messages are rebuilt from their decoded records. Since 0.7.0 `tests/test_navlink_routes.cpp`
does the same for the route entries (`rt_begin`, `rt_points`, `rt_end`, `rt_list`, `rt_get`, `err_not_found`): the requests are
rebuilt from their records (the CRC-32 of `rt_end` included), the answers are parsed and compared with the decoded fields, and the
scripted device of `tests/fake_t114.hpp` answers the six requests with the vectors' own bytes. Since 0.8.0 (Follow route)
`tests/test_navlink_follow.cpp` reads the `nav_state_get` entry (the request rebuilt, the 40-byte record parsed and every field
compared, every truncation refused) and the `nav_state_event` entry (the unsolicited 0x40 frame, which is no answer to any
request). The track, go-to (`nav_goto`), stream (`stream_set_nav`) and store-digest entries are only checked at frame level (Atlas
does not send those messages).

## nav-vectors.json (0.8.0)

The T114 vectors have no NAV_ROUTE or NAV_CTRL entry, so `nav-vectors.json` was made for Atlas (Follow route, phase A) in the same
layout (`name`, `what`, `request` and `response` with `type`, `seq`, `payload`, `body`, `framed`, `decoded`, `note`): 25 frames of
NAV_ROUTE (forward from the nearest leg, reverse from the first point, forward from the first point), NAV_CTRL (pause, resume, next,
previous, reverse, stop; next at the last point and controls when idle answered BAD_STATE, stop when idle OK) and NAV_STATE_GET
(idle, following, paused, after next, at the last point, stopped, reversed), and four error answers Atlas never provokes
(NOT_FOUND, BAD_PARAM for reverse 2 and for op 7, MALFORMED for a short NAV_ROUTE). The entries depend on the ones before them;
before the first: HELLO and the upload of the route "Paris walk" (id 0x1234, the three points of `rt_points` above), a fix at
48.8584 N 2.2870 E; a fix at 48.8590 N 2.3100 E before `nav_state_route`; a stop (seq 26) before the errors.

How it was made: the T114 firmware repository at v0.11.0 (commit 8aa4656) was read, not changed. Its host simulator
(`tools/test/navlink_sim.cpp` with the real `lib/navlink` server and `lib/navcore` engine, `NAVLINK_MAX_WP=128`,
`NAVLINK_MAX_RT=16`) was built with g++ in WSL instead of zig, checked first by running the repository's own
`tools/test/navlink_vectors.py` against it (it reproduced the committed `navlink-vectors.json`, 31 vectors), then driven by a
script of this work through that file's `Sim` class; the decoded fields come from the reference Python codec
(`tools/navlink/navlink.py`). sha256 f2e2e2b5...85ab. Not captured from a physical device; the positions are public landmarks.

`tests/test_navlink_follow.cpp` rebuilds every request Atlas can build from its fields, byte for byte (the error entries with a
payload Atlas never builds are recognised and skipped), parses every answer against the decoded fields, and has the scripted
device answer the same requests in the same order: the same statuses always, the same bytes for the NAV_ROUTE and NAV_CTRL
answers and the idle states, the same flags, mode, route, leg, legs and target for the states while navigating (the scripted
device does not compute bearings, distances or times).

The vectors were made by the firmware's host simulator, not captured from a physical device (the T114 repository says so, section
5.6a of its `docs/NAVLINK.md`): the device identity in them (`a0a1...`), the model (`sim`) and the firmware text (`test`) are the
simulator's, not a real board's. Nothing here comes from a person's device or position (the coordinates are public landmarks).
