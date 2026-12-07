# Places fixtures

Made-up places only. The coordinates are in the open sea (12.34 N, 65.43 E); no real place, address or name is in any file.

- `sample.gpx`: a GPX 1.1 file written by hand for the tests, the docs and the board test. It has 11 waypoints with a position
  (plain, with elevation, with a time zone, with entities and CDATA, with an unknown extension, Japanese and Chinese names, a name
  of 85 characters, a nameless one, a copy of "Cafe" in lower case at the same point), 3 without a usable position (latitude 95,
  no latitude, not a number), a route and a track (not read). Reading it gives 14 waypoints, 3 without a position, 11 places;
  importing it into an empty store adds 10 places and skips 1 as "Already here" (the lower case copy of "Cafe").
- `golden-write.gpx`: what `write_gpx` writes for the places built in `tests/test_places_gpx.cpp` (the test compares byte for byte).
- `broken.gpx` (cut in the middle of a name) and `tracks-only.gpx` (one track, no waypoint): the scenes of the import's two error dialogs.
- The tests build every hostile or broken file in code (truncated, mismatched, deep, entity bombs, huge) instead of keeping files.
