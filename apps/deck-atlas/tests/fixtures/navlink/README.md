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
scripted device of `tests/fake_t114.hpp` answers the six requests with the vectors' own bytes. The track, navigation and
store-digest entries are only checked at frame level (Atlas has no use for their bodies and does not send those messages).

The vectors were made by the firmware's host simulator, not captured from a physical device (the T114 repository says so, section
5.6a of its `docs/NAVLINK.md`): the device identity in them (`a0a1...`), the model (`sim`) and the firmware text (`test`) are the
simulator's, not a real board's. Nothing here comes from a person's device or position (the coordinates are public landmarks).
