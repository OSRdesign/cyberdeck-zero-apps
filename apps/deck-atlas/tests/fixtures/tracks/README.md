# Track fixtures

Made-up tracks only, in the open sea (12.3 N, 65.4 E); no real place, address or name is in any file.

- `walk-basic.gpx`: one track "Harbour loop", one segment of 4 points 0.001 degree of latitude apart (111.1949 m each on the sphere of
  6371 km), with elevation 100, 101, 104, 100.5 and a time every 10 s. By hand: distance 333.5848 m, time 30 s, average 11.1195 m/s,
  climb with the 3 m filter +4.0 / -3.5 (101 is under the filter, 104 is 4 m above 100, 100.5 is 3.5 m under 104), lowest 100, highest 104.
  The extra tags (`metadata`, `desc`) are not read.
- `three-segments.gpx`: "Three pieces": segments of 2, 3, 0 and 1 points (an empty `<trkseg/>` between). 3 segments with points; distance
  111.1949 + 2 x 111.1949 = 333.5848 m (nothing across the gaps); time 60 + 60 + 0 = 120 s (the pauses between pieces are not counted).
- `no-ele-no-time.gpx`: GPX 1.0, 3 points, no usable elevation or time (a point with `not a number` and `yesterday`).
- `cjk-names.gpx`: two tracks with Japanese and Chinese names (one with an entity), the second one dated before the first.
- `preview.gpx`: for the import preview: a waypoint and a route (ignored), two good tracks (the second has a point at latitude 95, skipped),
  an empty one, one without times.
- `routes-only.gpx`: a route and nothing else (no tracks in the file).
- `damaged.gpx`: `walk-basic.gpx` cut after 520 bytes, inside the third point.
- Hostile and broken inputs are built in code by `tests/test_tracks_gpx.cpp`.
