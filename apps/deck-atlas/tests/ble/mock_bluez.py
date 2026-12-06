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
                          [--drop-after S --away S] [--silent-after S] [--report FILE]

--connected: bluetoothd already holds the link (the launcher's auto-connect): the device starts Connected and resolved.
--drop-after S --away S: the GPS goes out of range S s after the notifications start (the link drops, Connect fails) for --away s.
--silent-after S: the GPS stays connected but stops sending positions after S s.  --auth-fail: Connect answers
AuthenticationFailed (the key no longer fits).  --no-adapter: no Adapter1 object.  All coordinates are invented.
On SIGTERM the report (one key=value per line) goes to --report.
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


report = {"connects": 0, "disconnects": 0, "start_notify": 0, "stop_notify": 0, "reads": 0, "forbidden": [], "drops": 0,
          "notifications": 0, "calls": []}


def forbid(name):
    report["forbidden"].append(name)


def frame(step, status=1):
    """Location and Speed: speed, location, elevation, heading, UTC; invented walk near 46.8 N 8.2 E."""
    flags = 0x0001 | 0x0004 | 0x0008 | 0x0010 | 0x0040 | (status << 7) | 0x0200
    b = struct.pack("<HH", flags, 111) + struct.pack("<ii", 468000000 + step * 9, 82000000 + step * 26)
    e = 41200 + step * 3
    b += bytes([e & 255, (e >> 8) & 255, (e >> 16) & 255]) + struct.pack("<H", 10800) + struct.pack("<HBBBBB", 2026, 12, 5, 21, 56, step % 60)
    return b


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
    def __init__(self, bus, world, path, svc, uuid, flags, value=b""):
        super().__init__(bus, path, {"org.bluez.GattCharacteristic1": {
            "UUID": uuid, "Service": dbus.ObjectPath(svc), "Flags": dbus.Array(flags, signature="s"), "Notifying": False,
            "MTU": dbus.UInt16(247)}})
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
        if self.dev and args.connected:
            self.dev.props["org.bluez.Device1"].update(Connected=True)
            self.resolve()

    def objects(self):
        return ([self.adapter, self.dev] if self.adapter else []) + self.gatt

    def resolve(self):
        if self.args.no_lns:
            self.dev.set("org.bluez.Device1", ServicesResolved=True)
            return
        if not self.gatt:
            def svc(path, uuid):
                return Obj(self.bus, path, {"org.bluez.GattService1": {"UUID": uuid, "Device": dbus.ObjectPath(DEV), "Primary": True}})
            s1, s2, s3 = DEV + "/service0025", DEV + "/service0019", DEV + "/service000e"
            self.ls = Chr(self.bus, self, s1 + "/char0027", s1, LS, ["notify"])
            pq = Chr(self.bus, self, s1 + "/char002a", s1, PQ, ["read", "notify"], bytes([0xA3, 0, 6, 14, 14]))
            ft = Chr(self.bus, self, s1 + "/char002d", s1, FEAT, ["read"], bytes([0xDD, 0x8E, 0x10, 0]))
            self.gatt = [svc(s1, LNS), self.ls, pq, ft]
            if not self.args.no_battery:
                self.gatt += [svc(s2, BAT), Chr(self.bus, self, s2 + "/char001a", s2, BATL, ["read", "notify"], bytes([95]))]
            self.gatt += [svc(s3, DIS), Chr(self.bus, self, s3 + "/char0010", s3, SW, ["read"], b"0.10.0")]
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
