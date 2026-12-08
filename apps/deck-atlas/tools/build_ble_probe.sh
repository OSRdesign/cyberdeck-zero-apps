#!/bin/sh
# Builds tools/ble_probe.cpp (the Bluetooth GPS source of src/core against BlueZ) in WSL:
#   wsl -e sh /mnt/c/CLAUDE/zero7/apps-atlas-p1/apps/deck-atlas/tools/build_ble_probe.sh [cross|host|both] [OUT_DIR]
#   cross: aarch64 for a board (libstdc++ linked in; libsystemd.so.0 is opened at run time) -> OUT_DIR/ble_probe
#   host:  the PC with ASan + UBSan, for tests/ble/run_mock.sh -> OUT_DIR/ble_probe-host   (tsan: ThreadSanitizer -> ble_probe-tsan)
set -e
here=$(cd "$(dirname "$0")" && pwd)
app=$(cd "$here/.." && pwd)
mode=${1:-both}
out=${2:-${CDK_BUILD:-$HOME/cdk-build/atlas-p1}/ble-probe}
mkdir -p "$out"
srcs="$here/ble_probe.cpp $app/src/core/ble_types.cpp $app/src/core/ble_source.cpp $app/src/core/ble_thread.cpp $app/src/core/bluez_backend.cpp $app/src/core/lns.cpp $app/src/core/gps_fix.cpp $app/src/core/gps_sky.cpp $app/src/core/nmea.cpp $app/src/core/navlink_codec.cpp $app/src/core/navlink_plan.cpp $app/src/core/navlink_client.cpp $app/src/core/navlink_bt.cpp $app/src/core/place.cpp $app/src/core/places_geo.cpp"
if [ "$mode" = cross ] || [ "$mode" = both ]; then
    # shellcheck disable=SC2086
    flock /tmp/wsl-build.lock aarch64-linux-gnu-g++ -std=c++17 -Wall -Wextra -O2 -I"$app/src/core" $srcs -static-libstdc++ -static-libgcc -lpthread -ldl -o "$out/ble_probe"
    aarch64-linux-gnu-strip "$out/ble_probe"
    echo "== $out/ble_probe: $(stat -c %s "$out/ble_probe") bytes"
fi
if [ "$mode" = host ] || [ "$mode" = both ]; then
    # shellcheck disable=SC2086
    flock /tmp/wsl-build.lock g++ -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer \
        -I"$app/src/core" $srcs -lpthread -ldl -o "$out/ble_probe-host"
    echo "== $out/ble_probe-host"
fi
if [ "$mode" = tsan ]; then
    # shellcheck disable=SC2086
    flock /tmp/wsl-build.lock g++ -std=c++17 -Wall -Wextra -O1 -g -fsanitize=thread -I"$app/src/core" $srcs -lpthread -ldl -o "$out/ble_probe-tsan"
    echo "== $out/ble_probe-tsan"
fi
