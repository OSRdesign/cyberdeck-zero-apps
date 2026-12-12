# Route fixtures

Made-up routes only, in the open sea (12.3 N, 65.4 E); no real place, address or name is in any file.

- `coast-walk.gpx`: one route "Coast walk" of 4 points 0.001 degree of latitude apart (111.1949 m each on the sphere of 6371 km, so
  333.5848 m in all), three of them named ("Start", "Old harbour gate", "End"); the first has elevation 5 and a time, the last an
  elevation and a time that are not usable. Also a waypoint, a track, `metadata`, `desc`, `sym` and an `<rte>` inside `<extensions>`:
  none of them is a route or a route field.
- `mixed.gpx`: for the import counts: a route with a Japanese name (27 bytes; the BLE GPS keeps the first 8 characters, 24 bytes)
  and a named point, a route of one point ("No points"), a route with a point at latitude 95 and one without a latitude (both skipped,
  2 good points stay), a route without a name, and an empty route.
- Hostile, broken, cut and very long inputs are built in code by `tests/test_routes_gpx.cpp`; `tests/fixtures/tracks/routes-only.gpx`
  is read too.
