#!/bin/sh
# The Bluetooth GPS backend of Deck Atlas (src/core: BluezBackend over sd-bus behind BleThread, BleGpsSource, the LNS decoder)
# against a mock BlueZ (mock_bluez.py) on a private D-Bus, driven by tools/ble_probe built for the PC with ASan + UBSan (and
# once with ThreadSanitizer). No radio, no board. Needs dbus-daemon, python3 with dbus-python and PyGObject, libsystemd.so.0
# (WSL Ubuntu has them). About 5 minutes. Since 0.5.0 it also runs the NavLink transport and client (ble_probe navlink) against a mock T114.
#   wsl -e sh /mnt/c/CLAUDE/zero7/apps-atlas-p1/apps/deck-atlas/tests/ble/run_mock.sh
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
APP=$(cd "$HERE/../.." && pwd)
OUT=${OUT:-${TMPDIR:-/tmp}/deck-atlas-ble-mock}
ADDR=AA:BB:CC:00:11:22
rm -rf "$OUT"
mkdir -p "$OUT"
sh "$APP/tools/build_ble_probe.sh" host "$OUT" > "$OUT/build.log" 2>&1 || { tail -n 30 "$OUT/build.log"; exit 1; }
sh "$APP/tools/build_ble_probe.sh" tsan "$OUT" >> "$OUT/build.log" 2>&1 || { tail -n 30 "$OUT/build.log"; exit 1; }
PROBE=$OUT/ble_probe-host
cat > "$OUT/bus.conf" << EOT
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>session</type>
  <listen>unix:path=$OUT/bus</listen>
  <auth>EXTERNAL</auth>
  <policy context="default">
    <allow send_destination="*" eavesdrop="true"/>
    <allow eavesdrop="true"/>
    <allow own="*"/>
  </policy>
</busconfig>
EOT
dbus-daemon --config-file="$OUT/bus.conf" --nofork --nopidfile > "$OUT/daemon.log" 2>&1 &
DAEMON=$!
export DBUS_SYSTEM_BUS_ADDRESS="unix:path=$OUT/bus"
export ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=print_stacktrace=1
i=0
while [ ! -S "$OUT/bus" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done

pass=0
fail=0
MOCK=
start_mock() {
    rm -f "$OUT/report.txt"
    python3 "$HERE/mock_bluez.py" --report "$OUT/report.txt" "$@" > "$OUT/mock.log" 2>&1 &
    MOCK=$!
    i=0
    until grep -q "ready" "$OUT/mock.log" 2> /dev/null || [ $i -ge 50 ]; do sleep 0.1; i=$((i + 1)); done
}
stop_mock() {
    kill -TERM "$MOCK" 2> /dev/null
    wait "$MOCK" 2> /dev/null
}
ok() { pass=$((pass + 1)); echo "PASS $1"; }
ko() { fail=$((fail + 1)); echo "FAIL $1"; }
expect() { # what file pattern
    if grep -q -- "$3" "$2"; then ok "$1"; else ko "$1: no '$3' in $2"; fi
}
expect_not() {
    if grep -q -- "$3" "$2"; then ko "$1: '$3' in $2"; else ok "$1"; fi
}
probe() { # name args...
    n=$1
    shift
    timeout 90 "$PROBE" "$@" > "$OUT/$n.out" 2>&1
    echo "rc=$?" >> "$OUT/$n.out"
}
sane() { # name: no sanitizer report, and the app never called what a listener must not (the one write is NavLink RX, counted apart)
    for f in "$OUT/$1".out "$OUT/$1"_*.out; do
        [ -f "$f" ] && expect_not "$1: no ASan / UBSan / LSan report ($(basename "$f"))" "$f" "Sanitizer\|runtime error"
    done
    expect "$1: no forbidden call (pair, scan, agent, set, a write to anything but NavLink RX)" "$OUT/report.txt" "forbidden=(none)"
}

echo "== info: the paired devices that send a position"
start_mock
probe info info
stop_mock
expect "info: ready and powered" "$OUT/info.out" "started=1 ready=1 powered=1"
expect "info: the GPS is marked" "$OUT/info.out" "\* $ADDR \"T114-GPS\" paired=1 connected=0 lns=1"
expect "info: no connection was made" "$OUT/report.txt" "connects=0"
sane info

echo "== listen: connect, subscribe, a fix, the battery; Atlas opened the link so it lets go"
start_mock
probe listen listen $ADDR --seconds 8 --log
stop_mock
expect "listen: connecting" "$OUT/listen.out" "link connecting"
expect "listen: live" "$OUT/listen.out" "link live"
expect "listen: connected notice" "$OUT/listen.out" "notice Bluetooth GPS connected: probe"
expect "listen: a 3D fix with the decoded values" "$OUT/listen.out" "fix 3D 46.80[0-9]* 8.20[0-9]* speed 1.11 battery 95 fw 0.10.0"
expect "listen: PASS" "$OUT/listen.out" "^PASS"
expect "listen: opened by us" "$OUT/listen.out" "opened_by_us=1"
expect "listen: one Connect" "$OUT/report.txt" "connects=1"
expect "listen: it let go" "$OUT/report.txt" "disconnects=1"
expect "listen: three notifications switched on (position, quality, battery)" "$OUT/report.txt" "start_notify=3"
expect "listen: three switched off at the end" "$OUT/report.txt" "stop_notify=3"
expect "listen: the feature, the battery and the revision were read" "$OUT/report.txt" "reads=[3-9]"
expect "listen: the GPS path wrote nothing at all (no NavLink write either)" "$OUT/report.txt" "navlink_writes=0"
sane listen

echo "== a link bluetoothd already holds (the launcher's auto-connect): shared, never closed"
start_mock --connected
probe held listen $ADDR --seconds 6
stop_mock
expect "held: PASS" "$OUT/held.out" "^PASS"
expect "held: not opened by us" "$OUT/held.out" "opened_by_us=0"
expect "held: no Connect" "$OUT/report.txt" "connects=0"
expect "held: no Disconnect" "$OUT/report.txt" "disconnects=0"
sane held

echo "== the GPS walks away for 4 s and comes back: lost, then reconnected by itself"
start_mock --drop-after 3 --away 4
probe drop listen $ADDR --seconds 22
stop_mock
expect "drop: lost" "$OUT/drop.out" "notice Bluetooth GPS lost. Trying again."
expect "drop: back" "$OUT/drop.out" "notice Bluetooth GPS is back."
expect "drop: the link says lost" "$OUT/drop.out" "link lost"
expect "drop: PASS" "$OUT/drop.out" "^PASS"
if [ "$(grep -c '^link live' "$OUT/drop.out")" -ge 2 ]; then ok "drop: live twice"; else ko "drop: live twice"; fi
sane drop

echo "== the GPS stays connected but sends nothing: lost after 10 s"
start_mock --silent-after 3
probe silent listen $ADDR --seconds 20
stop_mock
expect "silent: lost" "$OUT/silent.out" "notice Bluetooth GPS lost. Trying again."
expect "silent: the notifications were closed" "$OUT/report.txt" "stop_notify=[3-9]"
sane silent

echo "== the pairing is gone (Connect refused for authentication)"
start_mock --auth-fail
probe auth listen $ADDR --seconds 6
stop_mock
expect "auth: not paired" "$OUT/auth.out" "link not-paired"
expect "auth: the notice" "$OUT/auth.out" "notice probe is not paired any more."
expect "auth: FAIL (no fix)" "$OUT/auth.out" "FAIL no fix"
sane auth

echo "== Bluetooth off: no try, nothing switched on"
start_mock --powered off
probe off listen $ADDR --seconds 5
stop_mock
expect "off: the link says it" "$OUT/off.out" "link bluetooth-off"
expect "off: the notice" "$OUT/off.out" "notice Bluetooth is off."
expect "off: no Connect" "$OUT/report.txt" "connects=0"
sane off

echo "== no adapter"
start_mock --no-adapter
probe noadapter listen $ADDR --seconds 4
stop_mock
expect "noadapter: no Bluetooth" "$OUT/noadapter.out" "link no-bluetooth"
sane noadapter

echo "== no bluetoothd at all (nobody owns org.bluez)"
probe nobluez listen $ADDR --seconds 4
echo "(no mock running)" > "$OUT/report.txt"
echo "forbidden=(none)" >> "$OUT/report.txt"
expect "nobluez: no Bluetooth" "$OUT/nobluez.out" "link no-bluetooth"
sane nobluez

echo "== a device with no Location and Navigation service"
start_mock --no-lns
probe nolns listen $ADDR --seconds 8
stop_mock
expect "nolns: no service" "$OUT/nolns.out" "link no-service"
sane nolns

echo "== a GPS with no battery"
start_mock --no-battery
probe nobat listen $ADDR --seconds 6
stop_mock
expect "nobat: a fix with no battery" "$OUT/nobat.out" "fix 3D .* battery -1"
expect "nobat: two notifications switched on" "$OUT/report.txt" "start_notify=2"
sane nobat

echo "== NavLink (0.5.0): connect, HELLO, list, send three places, list again: the real backend, transport and client"
start_mock
probe nav navlink $ADDR --seconds 25 --log
stop_mock
expect "nav: PASS" "$OUT/nav.out" "^PASS"
expect "nav: connected" "$OUT/nav.out" "link connected"
expect "nav: opened by us" "$OUT/nav.out" "opened_by_us=1"
expect "nav: the MTU came from BlueZ" "$OUT/nav.out" "mtu 247"
expect "nav: HELLO read the firmware and feature bit 8" "$OUT/nav.out" "hello fw 0.11.0 wp2 1"
expect "nav: the plan sent three" "$OUT/nav.out" "plan new 3 there 0 noroom 0"
expect "nav: three stored" "$OUT/nav.out" "sent 3 of 3"
expect "nav: the mock holds three" "$OUT/report.txt" "navlink_store=3"
expect "nav: the list read them back" "$OUT/nav.out" "found 3"
expect "nav: every GATT write was a write with response, within MTU - 3" "$OUT/report.txt" "navlink_bad_options=0"
expect "nav: the server dropped no frame (CRC and COBS right on the wire)" "$OUT/report.txt" "navlink_bad_frames=0"
expect "nav: a HELLO, three puts, two lists" "$OUT/report.txt" "navlink_hello=1"
expect "nav: one subscription (the TX characteristic)" "$OUT/report.txt" "start_notify=1"
expect "nav: switched off at the end" "$OUT/report.txt" "stop_notify=1"
expect "nav: the link it opened was let go" "$OUT/report.txt" "disconnects=1"
expect_not "nav: no log line carries the address" "$OUT/nav.out" "AA:BB:CC"
sane nav

echo "== NavLink with an MTU of 23: frames of up to 243 bytes in pieces of 20, answers in pieces of 20"
start_mock --mtu 23
probe nav23 navlink $ADDR --seconds 40
stop_mock
expect "nav23: PASS" "$OUT/nav23.out" "^PASS"
expect "nav23: mtu 23" "$OUT/nav23.out" "mtu 23"
expect "nav23: no write above 20 bytes" "$OUT/report.txt" "navlink_max_write=20"
expect "nav23: no bad frame" "$OUT/report.txt" "navlink_bad_frames=0"
sane nav23

echo "== NavLink on a link bluetoothd already holds (the GPS's): shared, never disconnected"
start_mock --connected
probe navheld navlink $ADDR --seconds 25
stop_mock
expect "navheld: PASS" "$OUT/navheld.out" "^PASS"
expect "navheld: not opened by us" "$OUT/navheld.out" "opened_by_us=0"
expect "navheld: no Connect" "$OUT/report.txt" "connects=0"
expect "navheld: no Disconnect" "$OUT/report.txt" "disconnects=0"
sane navheld

echo "== the GPS and NavLink at the same time on one T114: one link, two clients of one bluetoothd"
start_mock
probe gps_and_nav_gps listen $ADDR --seconds 24 &
GPSPID=$!
sleep 4
probe gps_and_nav_nav navlink $ADDR --seconds 18 --keep
wait $GPSPID
stop_mock
expect "both: the GPS kept its fix" "$OUT/gps_and_nav_gps.out" "^PASS"
expect "both: NavLink worked" "$OUT/gps_and_nav_nav.out" "^PASS"
expect "both: NavLink found the link the GPS opened" "$OUT/gps_and_nav_nav.out" "opened_by_us=0"
expect "both: one Connect only" "$OUT/report.txt" "connects=1"
expect "both: three LNS notifications and the NavLink TX" "$OUT/report.txt" "start_notify=4"
expect "both: the three places arrived" "$OUT/report.txt" "navlink_store=3"
expect "both: the GPS let go at its end, once" "$OUT/report.txt" "disconnects=1"
sane gps_and_nav

echo "== NavLink: the characteristics refuse (the link is not authenticated)"
start_mock --navlink-denied
probe navden navlink $ADDR --seconds 8
stop_mock
expect "navden: not paired" "$OUT/navden.out" "link not paired"
expect "navden: FAIL" "$OUT/navden.out" "^FAIL no link"
expect "navden: nothing written" "$OUT/report.txt" "navlink_writes=0"
sane navden

echo "== NavLink: no NavLink service (firmware before 0.4)"
start_mock --no-navlink
probe nonav navlink $ADDR --seconds 8
stop_mock
expect "nonav: firmware too old" "$OUT/nonav.out" "link firmware too old"
expect "nonav: nothing written" "$OUT/report.txt" "navlink_writes=0"
sane nonav

echo "== NavLink: Bluetooth off"
start_mock --powered off
probe navoff navlink $ADDR --seconds 5
stop_mock
expect "navoff: the link says it" "$OUT/navoff.out" "link bluetooth off"
expect "navoff: no Connect" "$OUT/report.txt" "connects=0"
sane navoff

echo "== ThreadSanitizer: the worker thread and the UI thread"
start_mock --drop-after 2 --away 2
TSAN_OPTIONS="halt_on_error=1" timeout 90 "$OUT/ble_probe-tsan" listen $ADDR --seconds 12 > "$OUT/tsan.out" 2>&1
echo "rc=$?" >> "$OUT/tsan.out"
stop_mock
expect_not "tsan: no data race" "$OUT/tsan.out" "ThreadSanitizer"
expect "tsan: PASS" "$OUT/tsan.out" "^PASS"
start_mock
TSAN_OPTIONS="halt_on_error=1" timeout 90 "$OUT/ble_probe-tsan" navlink $ADDR --seconds 25 > "$OUT/tsan-nav.out" 2>&1
echo "rc=$?" >> "$OUT/tsan-nav.out"
stop_mock
expect_not "tsan: no data race in the NavLink run" "$OUT/tsan-nav.out" "ThreadSanitizer"
expect "tsan: the NavLink run PASS" "$OUT/tsan-nav.out" "^PASS"

kill "$DAEMON" 2> /dev/null
wait "$DAEMON" 2> /dev/null
echo "ble mock: $pass passed, $fail failed (outputs in $OUT)"
[ $fail -eq 0 ]
