#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""A small stand-in for BlueZ 5.82 and one paired Bluetooth GPS (a T114-GPS look-alike), on a PRIVATE D-Bus, for run_mock.sh.

It plays what the Deck Atlas backend (src/core/bluez_backend.cpp) uses: ObjectManager (GetManagedObjects, InterfacesAdded /
Removed), Properties (PropertiesChanged), Device1 (Connect, Disconnect), GattCharacteristic1 (StartNotify, StopNotify, ReadValue)
of the Location and Navigation service (Location and Speed notifying once a second, Position Quality, LN Feature), the Battery
service and the Device Information software revision. Everything an app that only listens must never call is ALSO exported and
recorded as `forbidden`: Pair, CancelPairing, Adapter1.StartDiscovery / StopDiscovery / SetDiscoveryFilter / RemoveDevice,
AgentManager1.RegisterAgent / RequestDefaultAgent, Properties.Set, WriteValue, AcquireNotify, AcquireWrite. The report must say
forbidden= (none).

    python3 mock_bluez.py [--connected] [--powered off] [--no-adapter] [--no-lns] [--auth-fail] [--no-battery]
                          [--drop-after S --away S] [--silent-after S] [--no-navlink] [--navlink-denied] [--mtu N] [--report FILE]

--connected: bluetoothd already holds the link (the launcher's auto-connect): the device starts Connected and resolved.
--drop-after S --away S: the GPS goes out of range S s after the notifications start (the link drops, Connect fails) for --away s.
--silent-after S: the GPS stays connected but stops sending positions after S s.  --auth-fail: Connect answers
AuthenticationFailed (the key no longer fits).  --no-adapter: no Adapter1 object.  All coordinates are invented.
On SIGTERM the report (one key=value per line) goes to --report.

NavLink (0.5.0, T114 waypoints): the device also has the NavLink service (62d85b40-fb67-4348-9685-fee25e6a0001, RX ...0002 write, TX
...0003 notify) behind a small NavLink server in Python (HELLO, WP_PUT2, WP_LIST2 of firmware 0.11, the framing of docs/NAVLINK.md
written again here from the spec, not from the C++), so the real backend and the real client talk to something that is not their own
code. The ONLY write the mock allows is WriteValue on the RX characteristic with type "request"; a WriteValue on any other
characteristic is `forbidden`. --no-navlink: no NavLink service (firmware before 0.4). --navlink-denied: StartNotify on TX answers
NotPermitted (the link is not authenticated). --mtu N: the MTU property of the characteristics (and the size of a notification, N - 3).
The report counts navlink_writes (GATT writes), navlink_bad_options (a write that was not a "request"), navlink_hello, navlink_puts,
navlink_lists, navlink_store (waypoints held), navlink_bad_frames (frames dropped for CRC or COBS), navlink_max_write.
"""
import argparse
import signal
import struct
import sys

import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

LNS, LS, PQ, FEAT = "00001819-0000-1000-8000-00805f9b34fb", "00002a67-0000-1000-8000-00805f9b34fb", \
    "00002a69-0000-1000-8000-00805f9b34fb", "00002a6a-0000-1000-8000-00805f9b34fb"
BAT, BATL = "0000180f-0000-1000-8000-00805f9b34fb", "00002a19-0000-1000-8000-00805f9b34fb"
DIS, SW = "0000180a-0000-1000-8000-00805f9b34fb", "00002a28-0000-1000-8000-00805f9b34fb"
ADDR = "AA:BB:CC:00:11:22"
ADAPTER = "/org/bluez/hci0"
DEV = ADAPTER + "/dev_AA_BB_CC_00_11_22"
P = "org.freedesktop.DBus.Properties"
OM = "org.freedesktop.DBus.ObjectManager"


class Bad(dbus.exceptions.DBusException):
    def __init__(self, name, text=""):
        super().__init__(text or name)
        self._dbus_error_name = name


NAVSVC = "62d85b40-fb67-4348-9685-fee25e6a0001"
NRX, NTX = "62d85b40-fb67-4348-9685-fee25e6a0002", "62d85b40-fb67-4348-9685-fee25e6a0003"

report = {"connects": 0, "disconnects": 0, "start_notify": 0, "stop_notify": 0, "reads": 0, "forbidden": [], "drops": 0,
          "notifications": 0, "calls": [], "navlink_writes": 0, "navlink_bad_options": 0, "navlink_hello": 0, "navlink_puts": 0,
          "navlink_lists": 0, "navlink_store": 0, "navlink_bad_frames": 0, "navlink_max_write": 0}


def forbid(name):
    report["forbidden"].append(name)


def frame(step, status=1):
    """Location and Speed: speed, location, elevation, heading, UTC; invented walk near 46.8 N 8.2 E."""
    flags = 0x0001 | 0x0004 | 0x0008 | 0x0010 | 0x0040 | (status << 7) | 0x0200
    b = struct.pack("<HH", flags, 111) + struct.pack("<ii", 468000000 + step * 9, 82000000 + step * 26)
    e = 41200 + step * 3
    b += bytes([e & 255, (e >> 8) & 255, (e >> 16) & 255]) + struct.pack("<H", 10800) + struct.pack("<HBBBBB", 2026, 12, 5, 21, 56, step % 60)
    return b


# ---------------------------------------------------------------- the NavLink server (docs/NAVLINK.md, written from the spec)
def crc16(data, crc=0xFFFF):
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def cobs_encode(data):
    out, block, code = bytearray(), bytearray(), 1
    for b in data:
        if b == 0:
            out.append(code)
            out += block
            block.clear()
            code = 1
        else:
            block.append(b)
            code += 1
            if code == 0xFF:
                out.append(code)
                out += block
                block.clear()
                code = 1
    out.append(code)
    out += block
    return bytes(out)


def cobs_decode(data):
    out, i = bytearray(), 0
    while i < len(data):
        code = data[i]
        if code == 0 or i + code > len(data):
            raise ValueError("cobs")
        out += data[i + 1:i + code]
        i += code
        if code != 0xFF and i < len(data):
            out.append(0)
    return bytes(out)


def nl_frame(mtype, seq, payload):
    body = bytes([mtype, seq & 255]) + payload
    body += struct.pack("<H", crc16(body))
    return bytes([0xC0]) + cobs_encode(body) + b"\x00"


class Nav:
    """A T114 on firmware 0.11: HELLO, WP_PUT2 (stores by id), WP_LIST2. Notifications go out in pieces of mtu - 3 bytes."""

    def __init__(self, world, mtu):
        self.world = world
        self.mtu = mtu
        self.store = []        # dicts: id, lat, lon, alt, radius, symbol, flags, name (bytes), time
        self.buf = None
        self.tx = None

    def feed(self, data):
        for b in data:
            if self.buf is None:
                if b == 0xC0:
                    self.buf = bytearray()
                continue
            if b != 0:
                self.buf.append(b)
                if len(self.buf) > 300:
                    self.buf = None
                continue
            raw, self.buf = bytes(self.buf), None
            try:
                body = cobs_decode(raw)
                if len(body) < 4 or crc16(body[:-2]) != struct.unpack("<H", body[-2:])[0]:
                    raise ValueError("crc")
            except ValueError:
                report["navlink_bad_frames"] += 1
                continue
            self.request(body[0], body[1], body[2:-2])

    def reply(self, mtype, seq, status, body=b""):
        data = nl_frame(mtype | 0x80, seq, bytes([status]) + body)
        step = max(20, self.mtu - 3)
        for i in range(0, len(data), step):
            self.world.notify_value(self.tx, data[i:i + step])

    def request(self, mtype, seq, p):
        if mtype == 0x01:
            report["navlink_hello"] += 1
            name = b"T114"
            fw = b"0.11.0"
            body = struct.pack("<BHIHHHHHII", 1, 240, 0x35F, 128, 16, 1000, len(self.store), 0, len(self.store), 150000)
            body += bytes(range(0xB0, 0xB8)) + bytes([len(name)]) + name + bytes([len(fw)]) + fw
            self.reply(mtype, seq, 0, body)
        elif mtype == 0x13:
            report["navlink_puts"] += 1
            n, i, recs = p[0], 1, []
            try:
                for _ in range(n):
                    ln = p[i]
                    rec = p[i + 1:i + 1 + ln]
                    if len(rec) != ln:
                        raise IndexError
                    i += 1 + ln
                    wid, lat, lon, alt, radius, sym, flags, nl = struct.unpack_from("<IiihHBBB", rec, 0)
                    name = rec[19:19 + nl]
                    (tm,) = struct.unpack_from("<I", rec, 19 + nl)
                    if not (-900000000 <= lat <= 900000000 and -1800000000 <= lon <= 1800000000 and 1 <= nl <= 24):
                        raise ValueError
                    recs.append(dict(id=wid, lat=lat, lon=lon, alt=alt, radius=radius, symbol=sym, flags=flags, name=name, time=tm))
            except (IndexError, struct.error):
                self.reply(mtype, seq, 2)
                return
            except ValueError:
                self.reply(mtype, seq, 3)
                return
            for r in recs:
                for k, old in enumerate(self.store):
                    if old["id"] == r["id"]:
                        self.store[k] = r
                        break
                else:
                    if len(self.store) >= 128:
                        self.reply(mtype, seq, 6)
                        return
                    self.store.append(r)
            report["navlink_store"] = len(self.store)
            self.reply(mtype, seq, 0, bytes([len(recs)]))
        elif mtype == 0x14:
            report["navlink_lists"] += 1
            start, mx = struct.unpack("<HB", p[:3])
            recs, used = b"", 0
            n = 0
            for r in self.store[start:]:
                body = struct.pack("<IiihHBBB", r["id"], r["lat"], r["lon"], r["alt"], r["radius"], r["symbol"], r["flags"], len(r["name"]))
                body += r["name"] + struct.pack("<I", r["time"])
                rec = bytes([len(body)]) + body
                if used + len(rec) > 240 - 4 - 1 - 3 or n >= (mx or 255):
                    break
                recs += rec
                used += len(rec)
                n += 1
            self.reply(mtype, seq, 0, struct.pack("<HB", len(self.store), n) + recs)
        else:
            self.reply(mtype, seq, 1)


class Obj(dbus.service.Object):
    def __init__(self, bus, path, props):
        super().__init__(bus, path)
        self.path = path
        self.props = props

    def set(self, iface, **kv):
        self.props[iface].update(kv)
        self.PropertiesChanged(iface, dbus.Dictionary(kv, signature="sv"), dbus.Array([], signature="s"))

    @dbus.service.method(P, in_signature="ss", out_signature="v")
    def Get(self, iface, name):
        return self.props[iface][name]

    @dbus.service.method(P, in_signature="s", out_signature="a{sv}")
    def GetAll(self, iface):
        return self.props.get(iface, {})

    @dbus.service.method(P, in_signature="ssv")
    def Set(self, iface, name, value):
        forbid("Properties.Set " + name)

    @dbus.service.signal(P, signature="sa{sv}as")
    def PropertiesChanged(self, iface, changed, invalidated):
        pass


class Root(dbus.service.Object):
    def __init__(self, bus, world):
        super().__init__(bus, "/")
        self.world = world

    @dbus.service.method(OM, out_signature="a{oa{sa{sv}}}")
    def GetManagedObjects(self):
        return {o.path: o.props for o in self.world.objects()}

    @dbus.service.signal(OM, signature="oa{sa{sv}}")
    def InterfacesAdded(self, path, ifaces):
        pass

    @dbus.service.signal(OM, signature="oas")
    def InterfacesRemoved(self, path, ifaces):
        pass


class AgentManager(dbus.service.Object):
    def __init__(self, bus):
        super().__init__(bus, "/org/bluez")

    @dbus.service.method("org.bluez.AgentManager1", in_signature="os")
    def RegisterAgent(self, path, capability):
        forbid("RegisterAgent")

    @dbus.service.method("org.bluez.AgentManager1", in_signature="o")
    def RequestDefaultAgent(self, path):
        forbid("RequestDefaultAgent")


class Adapter(Obj):
    def __init__(self, bus, powered):
        super().__init__(bus, ADAPTER, {"org.bluez.Adapter1": {"Address": "88:A2:9E:B1:F6:FD", "Name": "mock", "Alias": "mock",
                                                                 "Powered": powered, "Discovering": False}})

    @dbus.service.method("org.bluez.Adapter1", in_signature="a{sv}")
    def SetDiscoveryFilter(self, f):
        forbid("SetDiscoveryFilter")

    @dbus.service.method("org.bluez.Adapter1")
    def StartDiscovery(self):
        forbid("StartDiscovery")

    @dbus.service.method("org.bluez.Adapter1")
    def StopDiscovery(self):
        forbid("StopDiscovery")

    @dbus.service.method("org.bluez.Adapter1", in_signature="o")
    def RemoveDevice(self, dev):
        forbid("RemoveDevice")


class Chr(Obj):
    def __init__(self, bus, world, path, svc, uuid, flags, value=b"", mtu=247):
        super().__init__(bus, path, {"org.bluez.GattCharacteristic1": {
            "UUID": uuid, "Service": dbus.ObjectPath(svc), "Flags": dbus.Array(flags, signature="s"), "Notifying": False,
            "MTU": dbus.UInt16(mtu)}})
        self.world = world
        self.uuid = uuid
        self.value = value

    @dbus.service.method("org.bluez.GattCharacteristic1", in_signature="a{sv}", out_signature="ay")
    def ReadValue(self, options):
        report["reads"] += 1
        if self.uuid not in (FEAT, BATL, SW, PQ):
            raise Bad("org.bluez.Error.NotPermitted")
        return dbus.Array(self.value, signature="y")

    @dbus.service.method("org.bluez.GattCharacteristic1", in_signature="aya{sv}")
    def WriteValue(self, value, options):
        if self.uuid == NRX and self.world.nav is not None:      # the one write Atlas makes: the NavLink RX characteristic
            data = bytes(bytearray(int(b) for b in value))
            report["navlink_writes"] += 1
            report["navlink_max_write"] = max(report["navlink_max_write"], len(data))
            if str(options.get("type", "")) != "request" or len(data) > max(20, self.world.nav.mtu - 3):
                report["navlink_bad_options"] += 1
            self.world.nav.feed(data)
            return
        forbid("WriteValue " + self.uuid[4:8])

    @dbus.service.method("org.bluez.GattCharacteristic1", in_signature="a{sv}", out_signature="hq")
    def AcquireNotify(self, options):
        forbid("AcquireNotify")
        raise Bad("org.bluez.Error.NotSupported")

    @dbus.service.method("org.bluez.GattCharacteristic1", in_signature="a{sv}", out_signature="hq")
    def AcquireWrite(self, options):
        forbid("AcquireWrite")
        raise Bad("org.bluez.Error.NotSupported")

    @dbus.service.method("org.bluez.GattCharacteristic1")
    def StartNotify(self):
        if self.uuid == NTX and self.world.args.navlink_denied:
            report["calls"].append("StartNotify refused " + self.uuid[-4:])
            raise Bad("org.bluez.Error.NotPermitted", "Not permitted")
        report["start_notify"] += 1
        report["calls"].append("StartNotify " + self.uuid[4:8])
        self.set("org.bluez.GattCharacteristic1", Notifying=True)
        if self.uuid == LS:
            self.world.begin_stream()
        elif self.uuid == PQ:
            self.world.notify_value(self, bytes([0xA3, 0, 6, 14, 14]))

    @dbus.service.method("org.bluez.GattCharacteristic1")
    def StopNotify(self):
        report["stop_notify"] += 1
        self.set("org.bluez.GattCharacteristic1", Notifying=False)
        if self.uuid == LS:
            self.world.streaming = False


class Device(Obj):
    def __init__(self, bus, world, args):
        uuids = [] if args.no_lns else [LNS, BAT, DIS, "00001800-0000-1000-8000-00805f9b34fb"]
        if not args.no_navlink:
            uuids.append(NAVSVC)
        props = {"Address": ADDR, "AddressType": "random", "Name": "T114-GPS", "Alias": "T114-GPS", "Paired": True, "Bonded": True,
                 "Trusted": True, "Connected": False, "ServicesResolved": False, "Adapter": dbus.ObjectPath(ADAPTER),
                 "UUIDs": dbus.Array(uuids, signature="s")}
        super().__init__(bus, DEV, {"org.bluez.Device1": props})
        self.world = world
        self.args = args

    @dbus.service.method("org.bluez.Device1", async_callbacks=("ok", "err"))
    def Connect(self, ok=None, err=None):
        report["connects"] += 1
        report["calls"].append("Connect")
        if self.args.auth_fail:
            GLib.timeout_add(100, lambda: err(Bad("org.bluez.Error.AuthenticationFailed", "Authentication Failed")) and False)
            return
        if not self.world.in_range:
            GLib.timeout_add(300, lambda: err(Bad("org.bluez.Error.Failed", "le-connection-abort-by-local")) and False)
            return
        self.set("org.bluez.Device1", Connected=True)

        def done():
            self.world.resolve()
            ok()
            return False
        GLib.timeout_add(100, done)

    @dbus.service.method("org.bluez.Device1")
    def Disconnect(self):
        report["disconnects"] += 1
        report["calls"].append("Disconnect")
        self.world.drop_link()

    @dbus.service.method("org.bluez.Device1", async_callbacks=("ok", "err"))
    def Pair(self, ok=None, err=None):
        forbid("Pair")
        err(Bad("org.bluez.Error.AlreadyExists"))

    @dbus.service.method("org.bluez.Device1")
    def CancelPairing(self):
        forbid("CancelPairing")


class World:
    def __init__(self, bus, args):
        self.bus = bus
        self.args = args
        self.in_range = True
        self.streaming = False
        self.step = 0
        self.silent = False
        self.root = Root(bus, self)
        self.manager = AgentManager(bus)
        self.adapter = None if args.no_adapter else Adapter(bus, args.powered != "off")
        self.dev = None if args.no_adapter else Device(bus, self, args)
        self.gatt = []
        self.ls = None
        self.nav = None
        if self.dev and args.connected:
            self.dev.props["org.bluez.Device1"].update(Connected=True)
            self.resolve()

    def objects(self):
        return ([self.adapter, self.dev] if self.adapter else []) + self.gatt

    def resolve(self):
        if self.args.no_lns and self.args.no_navlink:
            self.dev.set("org.bluez.Device1", ServicesResolved=True)
            return
        if not self.gatt:
            def svc(path, uuid):
                return Obj(self.bus, path, {"org.bluez.GattService1": {"UUID": uuid, "Device": dbus.ObjectPath(DEV), "Primary": True}})
            s1, s2, s3, s4 = DEV + "/service0025", DEV + "/service0019", DEV + "/service000e", DEV + "/service0040"
            if not self.args.no_lns:
                self.ls = Chr(self.bus, self, s1 + "/char0027", s1, LS, ["notify"])
                pq = Chr(self.bus, self, s1 + "/char002a", s1, PQ, ["read", "notify"], bytes([0xA3, 0, 6, 14, 14]))
                ft = Chr(self.bus, self, s1 + "/char002d", s1, FEAT, ["read"], bytes([0xDD, 0x8E, 0x10, 0]))
                self.gatt = [svc(s1, LNS), self.ls, pq, ft]
                if not self.args.no_battery:
                    self.gatt += [svc(s2, BAT), Chr(self.bus, self, s2 + "/char001a", s2, BATL, ["read", "notify"], bytes([95]))]
                self.gatt += [svc(s3, DIS), Chr(self.bus, self, s3 + "/char0010", s3, SW, ["read"], b"0.10.0")]
            if not self.args.no_navlink:
                self.nav = Nav(self, self.args.mtu)
                rx = Chr(self.bus, self, s4 + "/char0042", s4, NRX, ["write", "write-without-response"], mtu=self.args.mtu)
                self.nav.tx = Chr(self.bus, self, s4 + "/char0044", s4, NTX, ["notify"], mtu=self.args.mtu)
                self.gatt += [svc(s4, NAVSVC), rx, self.nav.tx]
            for o in self.gatt:
                self.root.InterfacesAdded(o.path, o.props)
        self.dev.set("org.bluez.Device1", ServicesResolved=True)

    def notify_value(self, chr_, data):
        chr_.set("org.bluez.GattCharacteristic1", Value=dbus.Array(data, signature="y"))

    def begin_stream(self):
        if self.streaming:
            return
        self.streaming = True
        self.step = 0
        self.tick()
        GLib.timeout_add(1000, self.tick)
        if self.args.drop_after:
            GLib.timeout_add(int(self.args.drop_after * 1000), self.walk_away)
        if self.args.silent_after:
            GLib.timeout_add(int(self.args.silent_after * 1000), self.go_silent)

    def tick(self):
        if not self.streaming:
            return False if self.ls is None or not self.ls.props["org.bluez.GattCharacteristic1"]["Notifying"] else self.streaming
        if not self.silent and self.dev.props["org.bluez.Device1"]["Connected"]:
            report["notifications"] += 1
            self.notify_value(self.ls, frame(self.step))
            self.step += 1
        return True

    def go_silent(self):
        self.silent = True
        return False

    def drop_link(self):
        self.streaming = False
        for o in self.gatt:
            if "org.bluez.GattCharacteristic1" in o.props:
                o.props["org.bluez.GattCharacteristic1"]["Notifying"] = False
        self.dev.set("org.bluez.Device1", Connected=False, ServicesResolved=False)

    def walk_away(self):
        report["drops"] += 1
        self.in_range = False
        self.drop_link()

        def back():
            self.in_range = True
            return False
        GLib.timeout_add(int(self.args.away * 1000), back)
        return False


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--connected", action="store_true")
    ap.add_argument("--powered", default="on")
    ap.add_argument("--no-adapter", action="store_true")
    ap.add_argument("--no-lns", action="store_true")
    ap.add_argument("--no-battery", action="store_true")
    ap.add_argument("--auth-fail", action="store_true")
    ap.add_argument("--no-navlink", action="store_true")
    ap.add_argument("--navlink-denied", action="store_true")
    ap.add_argument("--mtu", type=int, default=247)
    ap.add_argument("--drop-after", type=float, default=0)
    ap.add_argument("--away", type=float, default=3)
    ap.add_argument("--silent-after", type=float, default=0)
    ap.add_argument("--report", default="")
    args = ap.parse_args()
    DBusGMainLoop(set_as_default=True)
    bus = dbus.SystemBus()
    name = dbus.service.BusName("org.bluez", bus)          # noqa: F841
    World(bus, args)
    loop = GLib.MainLoop()

    def finish(*_):
        if args.report:
            with open(args.report, "w", encoding="utf-8") as f:
                for k, v in report.items():
                    if k == "forbidden":
                        f.write("forbidden=%s\n" % (",".join(v) if v else "(none)"))
                    elif k == "calls":
                        f.write("calls=%s\n" % ";".join(v))
                    else:
                        f.write("%s=%s\n" % (k, v))
        loop.quit()
    for sig in (signal.SIGTERM, signal.SIGINT):
        GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, sig, lambda: finish() or False)
    print("mock bluez ready", flush=True)
    loop.run()


if __name__ == "__main__":
    sys.exit(main())
