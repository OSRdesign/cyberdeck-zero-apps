# SPDX-License-Identifier: MIT
"""The parts of the 0.3.7 connection changes that a real bridge cannot be made to show on demand: RNS refusing to take a
connection down, a client that outlives its listening connection, an attach that fails, what a forked process keeps.
Bridge's verbs run against a stand-in for RNS; the configuration file is parsed for real (needs RNS's ConfigObj)."""
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
BRIDGE_DIR = os.path.dirname(HERE)
sys.path.insert(0, BRIDGE_DIR)
from reticulum_bridge import BridgeError, options, preflight, rnsconfig, service  # noqa: E402

try:
    import RNS
except ImportError:                                         # pragma: no cover
    RNS = None

CONFIG = """[reticulum]
  enable_transport = No

[interfaces]
  [[Link]]
    type = %s
    enabled = yes
    outgoing = %s
    listen_ip = 127.0.0.1
    listen_port = %d
"""

FORKED = r"""
import json, os, socket, subprocess, sys
sys.path.insert(0, sys.argv[1])
from reticulum_bridge import forkguard
forkguard.install()
lsock = socket.socket()
lsock.bind(("127.0.0.1", 0))
lsock.listen(1)
a, b = socket.socketpair()
r, w = os.pipe()
master, slave = os.openpty()
lock = os.open(os.path.join(sys.argv[2], "bridge.lock"), os.O_CREAT | os.O_RDWR, 0o600)
plain = os.open(os.path.join(sys.argv[2], "plain"), os.O_CREAT | os.O_RDWR, 0o600)
hold_r, hold_w = os.pipe()
pid = os.fork()
if pid == 0:
    os.close(hold_w)
    os.read(hold_r, 1)                                       # stay alive while the parent looks
    os.write(w, b"pipe works")
    os._exit(0)
# fork() has returned: the new process must already hold nothing
child = {fd: os.readlink("/proc/%d/fd/%d" % (pid, fd)) for fd in
         (lsock.fileno(), a.fileno(), b.fileno(), slave, lock, plain, w)}
out = {"socket": [child[lsock.fileno()], child[a.fileno()], child[b.fileno()]], "tty": child[slave],
       "lock": child[lock], "plain": child[plain], "pipe": child[w]}
port = lsock.getsockname()[1]
socket.create_connection(("127.0.0.1", port), 2).close()
out["parent_still_listens"] = bool(lsock.accept())
a.sendall(b"x")
out["parent_pair"] = b.recv(1) == b"x"
lsock.close()
again = socket.socket()
again.bind(("127.0.0.1", port))                             # no SO_REUSEADDR: fails if anything still listens
again.listen(1)
out["rebound"] = True
os.close(hold_w)
out["from_child"] = os.read(r, 64).decode()
os.waitpid(pid, 0)
out["exec"] = subprocess.run(["true"]).returncode
print(json.dumps(out))
"""


class FakeRNS:
    """The management calls and get_interface_stats() of RNS.Reticulum over a list of running interfaces."""

    def __init__(self, test):
        self.test, self.live, self.calls = test, [], []
        self.refuse_detach, self.attach_result, self.orphan = set(), True, False

    def add(self, name, parent=None):
        self.live.append({"short_name": name, "type": "T", "hash": b"h-" + name.encode(), "status": True,
                          **({"parent_interface_name": parent, "parent_interface_hash": b"h-" + parent.encode()}
                             if parent else {})})

    def names(self):
        return [i["short_name"] for i in self.live]

    def get_interface_stats(self):
        return {"interfaces": [dict(i) for i in self.live]}

    def detach_interface(self, name):
        self.calls.append(("detach", name))
        if name in self.refuse_detach:
            return False
        gone = [i for i in self.live if i["short_name"] == name]
        if not gone:
            return None
        self.live.remove(gone[-1])
        if not self.orphan:
            self.live = [i for i in self.live if i.get("parent_interface_name") != name]
        return True

    def attach_interface(self, name):
        self.calls.append(("attach", name, self.names()))
        self.test.assertEqual(open(self.test.bridge._marker()).read(), name)   # on disk while RNS creates it
        if isinstance(self.attach_result, Exception):
            raise self.attach_result
        if self.attach_result:
            self.add(name)
        return self.attach_result


class FakeServer:
    def __init__(self):
        self.events, self.stopped = [], False

    def post_event(self, *a, **k):
        self.events.append(a[0])

    def request_stop(self):
        self.stopped = True


@unittest.skipIf(RNS is None, "rns is not installed (run tests/run_tests.sh)")
class Changes(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="rnsreload-")
        self.addCleanup(shutil.rmtree, self.tmp, True)
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        self.port = s.getsockname()[1]
        s.close()
        self.step, service.DOWN_STEP = service.DOWN_STEP, 0.01
        self.addCleanup(setattr, service, "DOWN_STEP", self.step)

    def make(self, kind="TCPServerInterface", outgoing="True", mode="master", running=True):
        cfg, data, run = (os.path.join(self.tmp, n) for n in ("cfg", "data", "run"))
        for d in (cfg, data, run):
            os.makedirs(d, exist_ok=True)
        with open(os.path.join(cfg, "config"), "w") as f:
            f.write(CONFIG % (kind, outgoing, self.port))
        b = self.bridge = service.Bridge(cfg, data, run, use_lxmf=False)
        b.rns, b.mode, b.server = FakeRNS(self), mode, FakeServer()
        b.RNS = type("R", (), {"__version__": "fake"})
        if running:
            b.rns.add("Link")
        return b

    def section(self):
        return rnsconfig.interfaces(rnsconfig.read(self.bridge.config_path))["Link"]

    def refused(self, verb, params, code):
        with self.assertRaises(BridgeError) as c:
            self.bridge.dispatch(verb, dict(params, name="Link"), None)
        self.assertEqual(c.exception.code, code, c.exception.message)
        self.assertFalse(os.path.exists(self.bridge._marker()))
        return c.exception

    def stopped(self):
        import time
        end = time.monotonic() + 3
        while time.monotonic() < end and not self.bridge.server.stopped:
            time.sleep(0.05)
        return self.bridge.restart and self.bridge.server.stopped

    def test_01_reload_takes_down_before_it_brings_up(self):
        b = self.make()
        r = b.dispatch("iface.outgoing", {"name": "Link", "outgoing": False}, None)
        self.assertTrue(r["reloaded"])
        self.assertEqual(b.rns.calls, [("detach", "Link"), ("attach", "Link", [])])
        self.assertFalse(os.path.exists(b._marker()))

    def test_02_a_client_left_behind_is_removed_first(self):
        b = self.make()
        b.rns.add("Client on Link", parent="Link")
        b.rns.orphan = True
        b.dispatch("iface.outgoing", {"name": "Link", "outgoing": False}, None)
        self.assertIn(("detach", "Client on Link"), b.rns.calls)
        self.assertEqual(b.rns.calls[-1], ("attach", "Link", []))             # nothing of the old one was left

    def test_03_a_client_that_stays_ends_the_service(self):
        b = self.make()
        b.rns.add("Client on Link", parent="Link")
        b.rns.orphan, b.rns.refuse_detach = True, {"Client on Link"}
        self.refused("iface.outgoing", {"outgoing": False}, "restarting")
        self.assertEqual(self.section()["outgoing"], "False")
        self.assertNotIn("attach", [c[0] for c in b.rns.calls])
        self.assertTrue(self.stopped())

    def test_04_not_allowed_to_send_but_cannot_be_taken_down(self):
        b = self.make("I2PInterface")
        b.rns.refuse_detach = {"Link"}
        self.refused("iface.outgoing", {"outgoing": False}, "restarting")
        self.assertEqual((self.section()["enabled"], self.section()["outgoing"]), ("yes", "False"))
        self.assertTrue(self.stopped())

    def test_05_switched_off_but_cannot_be_taken_down(self):
        for verb, params in (("iface.enable", {"enabled": False}), ("iface.remove", {})):
            b = self.make("I2PInterface")
            b.rns.refuse_detach = {"Link"}
            self.refused(verb, params, "restarting")
            sections = rnsconfig.interfaces(rnsconfig.read(b.config_path))
            self.assertTrue("Link" not in sections or sections["Link"]["enabled"] == "no")
            self.assertTrue(self.stopped())

    def test_06_another_programs_connections(self):
        b = self.make("I2PInterface", mode="client")
        b.rns.refuse_detach = {"Link"}
        self.refused("iface.outgoing", {"outgoing": False}, "not_applied")
        self.assertFalse(b.restart)

    def test_07_attach_that_fails_leaves_it_off_and_not_sending(self):
        for result in (False, None, RuntimeError("boom")):
            b = self.make(outgoing="False")
            b.rns.attach_result = result
            e = self.refused("iface.outgoing", {"outgoing": True}, "attach_failed")
            self.assertIn("switched off", e.message)
            self.assertEqual((self.section()["enabled"], self.section()["outgoing"]), ("no", "False"))
            self.assertEqual(b.rns.live, [])
            self.assertIn("ifaces_changed", b.server.events)

    def test_08_edit_that_fails_leaves_it_off(self):
        b = self.make()
        b.rns.attach_result = False
        self.refused("iface.edit", {"options": {"listen_port": self.port}}, "attach_failed")
        self.assertEqual((self.section()["enabled"], self.section()["outgoing"], b.rns.live), ("no", "True", []))

    def test_09_a_connection_that_is_not_running_is_only_stored(self):
        b = self.make(running=False)
        r = b.dispatch("iface.outgoing", {"name": "Link", "outgoing": False}, None)
        self.assertEqual((r["reloaded"], b.rns.calls), (False, []))

    def test_10_off_covers_both_of_rns_keys(self):
        b = self.make()
        with open(b.config_path, "a") as f:
            f.write("    interface_enabled = yes\n")
        b.dispatch("iface.enable", {"name": "Link", "enabled": False}, None)
        self.assertEqual((self.section()["enabled"], self.section()["interface_enabled"]), ("no", "no"))

    def test_13_less_sending_that_cannot_be_stored_stops_the_connection(self):
        for verb, params in (("iface.outgoing", {"outgoing": False}), ("iface.enable", {"enabled": False})):
            b = self.make()

            def full(text):
                raise BridgeError("config_error", "cannot write the configuration: No space left on device.")
            b._write = full
            e = self.refused(verb, params, "config_error")
            self.assertIn("stopped", e.message)
            self.assertEqual(b.rns.live, [])

    def test_11_a_start_that_was_interrupted(self):
        b = self.make()
        b._mark("Link")
        b._recover()
        self.assertEqual(self.section()["enabled"], "no")
        self.assertFalse(os.path.exists(b._marker()))
        b._mark("No such connection")
        b._recover()
        self.assertFalse(os.path.exists(b._marker()))

    def test_12_held_back_for_the_start_and_put_back(self):
        b = self.make()
        before = rnsconfig.read(b.config_path)
        other = socket.socket()
        other.bind(("127.0.0.1", self.port))
        other.listen(1)
        self.addCleanup(other.close)
        wait, preflight.PORT_WAIT = preflight.check.__defaults__, 0.2
        preflight.check.__defaults__ = (0.2, None)
        self.addCleanup(setattr, preflight.check, "__defaults__", wait)
        held = b._hold_back()
        self.assertEqual((list(held), self.section()["enabled"]), (["Link"], "no"))
        b._give_back(held)
        self.assertEqual(rnsconfig.read(b.config_path), before)


class Settings(unittest.TestCase):
    def test_01_what_a_listening_connection_needs(self):
        m = options.missing_required
        self.assertEqual(m("TCPServerInterface", {}), ["listen_port", "listen_ip"])
        self.assertEqual(m("TCPServerInterface", {"port": "1", "device": "eth0"}), [])
        self.assertEqual(m("BackboneInterface", {}), ["port", "listen_on"])
        self.assertEqual(m("BackboneInterface", {"listen_on": "0.0.0.0", "port": "1"}), [])
        self.assertEqual(m("BackboneInterface", {"remote": "host.invalid"}), ["target_port"])
        self.assertEqual(m("BackboneInterface", {"target_host": "host.invalid", "target_port": "1"}), [])
        self.assertEqual(m("UDPInterface", {}), [])

    def test_02_which_ports_are_looked_at(self):
        ports = lambda sec: [(a[2][0], a[2][1], a[3]) for a in preflight.listeners(sec)]
        self.assertEqual(ports({"type": "TCPServerInterface", "listen_ip": "127.0.0.1", "listen_port": "7", "port": "8"}),
                         [("127.0.0.1", 8, True)])                         # RNS: port wins over listen_port
        self.assertEqual(ports({"type": "TCPServerInterface", "device": "lo", "port": "8"}), [("127.0.0.1", 8, True)])
        self.assertEqual(ports({"type": "BackboneInterface", "remote": "host.invalid", "port": "8"}), [])
        self.assertEqual(ports({"type": "UDPInterface", "forward_ip": "127.0.0.1", "forward_port": "9"}), [])
        self.assertEqual(ports({"type": "UDPInterface", "listen_ip": "127.0.0.1", "listen_port": "9"}),
                         [("127.0.0.1", 9, False)])
        self.assertEqual(ports({"type": "TCPClientInterface", "target_host": "127.0.0.1", "target_port": "9"}), [])
        for bad in ({"type": "TCPServerInterface", "device": "no-such-dev", "port": "8"},
                    {"type": "TCPServerInterface", "listen_ip": "127.0.0.1", "port": "none"},
                    {"type": "UDPInterface", "device": "lo", "port": "8"}):
            with self.assertRaises(BridgeError, msg=bad):
                preflight.listeners(bad)


class Forked(unittest.TestCase):
    def test_01_a_forked_process_keeps_no_socket_terminal_or_lock(self):
        tmp = tempfile.mkdtemp(prefix="rnsfork-")
        self.addCleanup(shutil.rmtree, tmp, True)
        r = subprocess.run([sys.executable, "-c", FORKED, BRIDGE_DIR, tmp], capture_output=True, text=True, timeout=30)
        self.assertEqual(r.returncode, 0, r.stderr)
        import json
        out = json.loads(r.stdout)
        self.assertEqual(out["socket"], ["/dev/null"] * 3)
        self.assertEqual((out["tty"], out["lock"]), ("/dev/null", "/dev/null"))
        self.assertTrue(out["plain"].endswith("/plain"))
        self.assertTrue(out["pipe"].startswith("pipe:"))
        self.assertEqual((out["parent_still_listens"], out["parent_pair"], out["rebound"], out["from_child"], out["exec"]),
                         (True, True, True, "pipe works", 0))


if __name__ == "__main__":
    unittest.main()
