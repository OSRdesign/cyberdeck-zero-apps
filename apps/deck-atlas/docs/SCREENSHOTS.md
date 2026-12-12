# Deck Atlas: screenshots

Back to the [app page](../README.md).

## Screenshots

There are 19 pictures (there is no 06). 01-05 were captured on a Raspberry Pi 4B (800x480) and a Raspberry Pi 3A+
(480x800 portrait). Their maps are OpenTopoMap relief tiles fetched through the app's opt-in online source, with its
credit on the bottom edge; no own tiles, no position. 07-20 were rendered on a PC by the headless harness
(`build.sh host`) over synthetic data: invented positions and satellites (`tests/tools/gen_nmea.py`), made-up places and
files. 10, the GPS status page, was rendered at 0.2.1 with an invented position in the open ocean (30 N, 40 W). 11-13
are the Places renders of 0.4.0 (scenes `qa-places-map`, `qa-places-list-touch` and `qa-places-import`); 13 was
rendered again for the 0.6.0 draft, whose import also reads tracks. 14-17 are the BLE GPS renders of 0.5.0, rendered
again with the BLE GPS wording, against the harness's scripted T114. 18-20 are the Routes renders of 0.7.0 (scenes `qa-routes-list-touch`, `qa-routes-editor-touch` and
`qa-routes-send-preview`), made-up routes over the synthetic test map and the scripted T114. The Store shows all 19, in the order of their file
names.

| | |
| --- | --- |
| ![Map, Pi 4B](../screenshots/01-map-800x480-pi4b.png) | ![Map, Pi 3A+](../screenshots/02-map-480x800-pi3a.png) |
| Map tab, 800x480, captured on a Raspberry Pi 4B: OpenTopoMap relief, scale bar and credit on the bottom edge | Map tab, 480x800 portrait, captured on a Raspberry Pi 3A+: the GPS chip (receiver, no fix yet) and the follow button under the zoom buttons |
| ![Sources, Pi 3A+](../screenshots/03-sources-480x800-pi3a.png) | ![Settings, Pi 4B](../screenshots/04-settings-800x480-pi4b.png) |
| Sources tab, 480x800, captured on a Raspberry Pi 3A+: OpenTopoMap on, 653 of the 2,000 daily requests used | Settings tab, 800x480, captured on a Raspberry Pi 4B: units, display scale, offline mode, tile cache |
| ![GPS sky, Pi 3A+](../screenshots/05-gps-sky-480x800-pi3a.png) | |
| GPS status page, satellites card, 480x800, captured on a Raspberry Pi 3A+: sky plot (N up) and signal bars | |
| ![Chip states](../screenshots/07-gps-chip-states.png) | ![Terms 640](../screenshots/08-terms-640x480.png) |
| The GPS chip in its five states (no receiver, receiver and no fix, 2D or weak 3D, good 3D, stale) at 640x480, 480x320 and 320x480, rendered on a PC | Switching an online source on: its terms, once; 640x480, rendered on a PC |
| ![Terms 320](../screenshots/09-terms-320x480.png) | |
| The same terms on 320x480 (PDA mode), rendered on a PC | |
| ![GPS status page](../screenshots/10-gps-status-480x800.png) | |
| GPS status page: receiver, position and dilution of precision, 480x800, rendered on a PC | |
| ![Places map](../screenshots/11-places-map-640x480.png) | ![Places list](../screenshots/12-places-list-640x480.png) |
| Places (0.4.0) on the map: a pin with its bubble, the Menu button at the top left, 640x480, rendered on a PC over the synthetic test map; the places are made up | The Places list, 640x480, rendered on a PC; made-up places |
| ![GPX import](../screenshots/13-places-import-640x480.png) | |
| The GPX import preview (0.6.0 draft), 640x480, rendered on a PC from the made-up sample file: 10 places and 1 track to import, 4 skipped, and the Import row set to places and tracks | |
| ![BLE GPS page](../screenshots/14-t114-page-640x480.png) | ![Send preview](../screenshots/15-t114-send-preview-640x480.png) |
| The BLE GPS page, 640x480, rendered on a PC against the harness's scripted T114: the link card (with the battery the Bluetooth GPS gave) and the three rows; every value is invented | Send places to the BLE GPS, the preview, 640x480, rendered on a PC: what a send of 15 made-up places would do (nothing is written before Send) |
| ![Receive](../screenshots/16-t114-receive-480x800.png) | ![Pick places](../screenshots/17-t114-pick-480x320.png) |
| Receive from BLE GPS, 480x800, rendered on a PC: new waypoints and the marks made on the BLE GPS ticked, the ones already in Places greyed | Pick places to send, 480x320, rendered on a PC; made-up places |
| ![Routes list](../screenshots/18-routes-list-640x480.png) | ![Route editor](../screenshots/19-routes-editor-640x480.png) |
| The Routes list (0.7.0), 640x480, rendered on a PC; made-up routes | The route editor, 640x480, rendered on a PC over the synthetic test map: the crosshair, the numbered points, the plate and the buttons; a made-up route |
| ![Send route preview](../screenshots/20-routes-send-preview-640x480.png) | |
| Send a route to the BLE GPS, the preview, 640x480, rendered on a PC against the harness's scripted T114 (nothing is written before Send) | |
