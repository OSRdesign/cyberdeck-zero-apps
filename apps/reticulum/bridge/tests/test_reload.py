# SPDX-License-Identifier: MIT
"""A real bridge (RNS 1.6.1) whose connections are changed while it is busy, and connections that cannot come up (0.3.7).

RNS makes its proof-of-work stamps in forked worker processes, which inherit every open socket: a listening socket that
the bridge closed stayed open in a worker, the next bind failed ([Errno 98]) and RNS ended the process. The first class
holds the stamp workers (SIGSTOP, so that the announcement stamp does not finish) and changes the connections meanwhile. The second class asks for connections RNS cannot bring up: RNS ends the process on
such an error, so the bridge must refuse before it asks.
"""
import os
import signal
import socket
import sys
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bridgekit as kit  # noqa: E402

SERVER = "TCPServerInterface"
MISSING_PROGRAM = "/nonexistent/cdk-no-such-program"


def workers(pid):
    """The pids of the processes `pid` forked that are still running."""
    out = []
    for d in os.listdir("/proc"):
        if not d.isdigit():
            continue
        try:
            fields = kit.rd("/proc/%s/stat" % d).rsplit(")", 1)[1].split()
        except OSError:
            continue
        if int(fields[1]) == pid and fields[0] != "Z":
            out.append(int(d))
    return out


def sockets_of(pid):
    """The socket descriptors (above stderr) a process holds."""
    out = []
    try:
        for fd in os.listdir("/proc/%d/fd" % pid):
            try:
                if int(fd) > 2 and os.readlink("/proc/%d/fd/%s" % (pid, fd)).startswith("socket:"):
                    out.append(fd)
            except OSError:
                pass
    except OSError:
        pass
    return out


def connects(port):
    try:
        socket.create_connection(("127.0.0.1", port), 1).close()
        return True
    except OSError:
        return False


def holder(port=0, kind=socket.SOCK_STREAM):
    """Another program's socket on 127.0.0.1: (socket, port)."""
    s = socket.socket(socket.AF_INET, kind)
    s.bind(("127.0.0.1", port))
    if kind == socket.SOCK_STREAM:
        s.listen(1)
    return s, s.getsockname()[1]


class Base(unittest.TestCase):
    def setUp(self):
        self.nodes, self.socks = [], []

    def tearDown(self):
        for n in self.nodes:
            if n.proc:
                try:
                    os.killpg(n.proc.pid, signal.SIGKILL)     # also the (stopped) workers of a bridge that is gone
                except OSError:
                    pass
            n.stop(kill=True)
        for s in self.socks:
            s.close()

    def node(self, label="r", tmp=None):
        n = kit.Node(label, tmp=tmp)
        self.nodes.append(n)
        return n

    def hold(self, port=0, kind=socket.SOCK_STREAM):
        s, port = holder(port, kind)
        self.socks.append(s)
        return port

    def alive(self, n):
        self.assertIsNone(n.proc.poll(), "the bridge exited:\n" + n.logtext()[-3000:])

    def ask(self, n, verb, params, timeout=30):
        try:
            return n.request(verb, params, timeout)
        except (OSError, ConnectionError) as e:
            time.sleep(0.5)
            self.fail("%s: the bridge went away (%s), exit %s:\n%s" % (verb, e, n.proc.poll(), n.logtext()[-3000:]))

    def ok(self, n, verb, params):
        r = self.ask(n, verb, params)
        self.assertTrue(r.get("ok"), "%s %r refused: %r" % (verb, params, r.get("error")))
        return r["result"]

    def refused(self, n, verb, params, code):
        r = self.ask(n, verb, params)
        self.assertFalse(r.get("ok"), "%s %r was accepted: %r" % (verb, params, r.get("result")))
        self.assertEqual(r["error"]["code"], code, r["error"])
        self.alive(n)
        return r["error"]

    def server(self, n, name="Link", port=None, kind=SERVER, add_only=False, **extra):
        port = port or kit.free_port()
        opts = ({"listen_on": "127.0.0.1", "port": port} if kind == "BackboneInterface"
                else {"listen_ip": "127.0.0.1", "listen_port": port})
        opts.update(extra)
        self.ok(n, "iface.add", {"name": name, "type": kind, "options": opts})
        if not add_only:
            self.ok(n, "iface.enable", {"name": name})
        return port

    def state(self, n, name="Link"):
        i = n.iface(name)
        return i["enabled"], i["outgoing"], i["online"]


@unittest.skipIf(kit.RNS is None, "rns and lxmf are not installed (run tests/run_tests.sh)")
class WhileStamping(Base):
    def busy_node(self, kind=SERVER):
        """A bridge with a listening connection that may send, while RNS's stamp workers run. The workers are stopped
        (SIGSTOP): they keep what they were born with and the stamp does not finish, however fast the machine is."""
        for attempt in range(5):
            n = self.node().start()
            port = self.server(n, kind=kind)
            self.ok(n, "iface.outgoing", {"name": "Link", "outgoing": True})
            self.assertTrue(kit.wait_for(lambda: workers(n.proc.pid), 20, 0.02), "no stamp worker started")
            time.sleep(0.2)
            for pid in workers(n.proc.pid):
                try:
                    os.kill(pid, signal.SIGSTOP)
                except OSError:
                    pass
            if workers(n.proc.pid):
                return n, port
            n.stop(kill=True)                                       # a very short stamp: it was done already
        self.fail("every stamp finished within 0.2 s")

    def still_stamping(self, n):
        self.assertTrue(workers(n.proc.pid), "no stamp worker left: the test did not test what it is for")

    def test_01_two_sending_changes_in_a_row(self):
        n, port = self.busy_node()
        client = self.node("c").start()
        client.link_client(port)                                    # the other side is connecting
        for want in (False, True, False):
            self.ok(n, "iface.outgoing", {"name": "Link", "outgoing": want})
            self.alive(n)
            self.assertEqual(self.state(n), (True, want, True))
        self.still_stamping(n)
        self.assertTrue(connects(port))
        self.assertIn("outgoing = False", kit.rd(os.path.join(n.cfg, "config")))
        self.assertTrue(client.online(), "the other side did not come back")

    def test_02_workers_hold_no_socket(self):
        n, _ = self.busy_node()
        for pid in workers(n.proc.pid):
            self.assertEqual(sockets_of(pid), [], "worker %d" % pid)

    def test_03_off_on_edit_remove(self):
        n, port = self.busy_node()
        for _ in range(3):
            self.ok(n, "iface.enable", {"name": "Link", "enabled": False})
            self.assertFalse(connects(port), "still listening after it was switched off")
            self.ok(n, "iface.enable", {"name": "Link"})
            self.assertEqual(self.state(n), (True, True, True))
        other = kit.free_port()
        self.ok(n, "iface.edit", {"name": "Link", "options": {"listen_port": other}})
        self.assertEqual((connects(port), connects(other)), (False, True))
        self.ok(n, "iface.edit", {"name": "Link", "options": {"listen_port": port}})
        self.assertEqual((connects(port), connects(other)), (True, False))
        self.ok(n, "iface.remove", {"name": "Link"})
        self.assertFalse(connects(port))
        self.server(n, port=port)
        self.assertEqual(self.state(n), (True, False, True))
        self.still_stamping(n)
        self.alive(n)

    def test_04_backbone_and_udp(self):
        n, port = self.busy_node("BackboneInterface")
        udp = kit.free_port()
        self.server(n, "Datagrams", udp, "UDPInterface", forward_ip="127.0.0.1", forward_port=9)
        for want in (False, True, False):
            for name in ("Link", "Datagrams"):
                self.ok(n, "iface.outgoing", {"name": name, "outgoing": want})
                self.assertEqual(self.state(n, name), (True, want, True), name)
        self.assertTrue(connects(port))
        self.still_stamping(n)
        self.alive(n)

    def test_05_clients_connecting_during_the_changes(self):
        n, port = self.busy_node()
        stop = []
        import threading

        def hammer():
            held = []
            while not stop:
                try:
                    held.append(socket.create_connection(("127.0.0.1", port), 0.5))
                except OSError:
                    pass
                while len(held) > 5:
                    held.pop(0).close()
                time.sleep(0.01)
            for s in held:
                s.close()
        t = threading.Thread(target=hammer, daemon=True)
        t.start()
        try:
            for k in range(10):
                self.ok(n, "iface.outgoing", {"name": "Link", "outgoing": bool(k % 2)})
            self.ok(n, "iface.outgoing", {"name": "Link", "outgoing": False})
        finally:
            stop.append(True)
            t.join(5)
        self.alive(n)
        self.assertEqual(self.state(n), (True, False, True))


@unittest.skipIf(kit.RNS is None, "rns and lxmf are not installed (run tests/run_tests.sh)")
class CannotComeUp(Base):
    def assert_off(self, n, name="Link"):
        i = n.iface(name)
        self.assertEqual((i["enabled"], i["online"]), (False, False), i)
        self.assertEqual(n.call("status")["interfaces_up"].count(name), 0)

    def test_01_switch_on_a_port_in_use(self):
        n = self.node().start()
        port = self.hold()
        self.server(n, port=port, add_only=True)
        e = self.refused(n, "iface.enable", {"name": "Link"}, "busy")
        self.assertIn(str(port), e["message"])
        self.assert_off(n)
        self.socks.pop().close()
        self.ok(n, "iface.enable", {"name": "Link"})                # free again: it comes up
        self.assertEqual(self.state(n), (True, False, True))

    def test_02_edit_to_a_port_in_use(self):
        n = self.node().start()
        self.server(n)
        self.ok(n, "iface.outgoing", {"name": "Link", "outgoing": True})
        busy = self.hold()
        self.refused(n, "iface.edit", {"name": "Link", "options": {"listen_port": busy}}, "busy")
        self.assert_off(n)
        self.assertEqual(n.iface("Link")["options"]["listen_port"], str(busy))

    def test_03_port_taken_while_it_was_off_the_air(self):
        n = self.node().start()
        port = kit.free_port()
        self.server(n, port=port)
        self.ok(n, "iface.enable", {"name": "Link", "enabled": False})
        self.hold(port)
        self.refused(n, "iface.enable", {"name": "Link"}, "busy")
        self.assert_off(n)

    def test_04_udp_port_in_use_and_address_not_ours(self):
        n = self.node().start()
        port = self.hold(kind=socket.SOCK_DGRAM)
        self.server(n, "Datagrams", port, "UDPInterface", add_only=True)
        self.refused(n, "iface.enable", {"name": "Datagrams"}, "busy")
        self.assert_off(n, "Datagrams")
        self.server(n, add_only=True, listen_ip="192.0.2.1")
        self.refused(n, "iface.enable", {"name": "Link"}, "port_error")
        self.assert_off(n)

    def test_05_listener_without_its_settings(self):
        n = self.node().start()
        for name, kind, need in (("A", SERVER, ["listen_port", "listen_ip"]),
                                 ("B", "BackboneInterface", ["port", "listen_on"])):
            self.ok(n, "iface.add", {"name": name, "type": kind, "options": {}})
            e = self.refused(n, "iface.enable", {"name": name}, "incomplete")
            self.assertEqual(e["missing"], need)
            self.assert_off(n, name)

    def test_06_program_that_is_not_there(self):
        n = self.node().start()
        self.ok(n, "iface.add", {"name": "Link", "type": "PipeInterface", "options": {"command": MISSING_PROGRAM}})
        self.refused(n, "iface.enable", {"name": "Link"}, "not_found")
        self.assert_off(n)

    def test_07_rns_ends_the_process_for_another_reason(self):
        # an AX.25 connection without its call sign: nothing the bridge checks beforehand, RNS ends the process. The next
        # start must leave it off instead of failing the same way again.
        import pty
        master, slave = pty.openpty()
        self.addCleanup(os.close, master)
        tty = os.ttyname(slave)
        os.close(slave)                                             # or the bridge finds the port in use (by this test)
        n = self.node().start()
        self.server(n, "Other")
        self.ok(n, "iface.add", {"name": "Link", "type": "AX25KISSInterface", "options": {"port": tty}})
        try:
            r = n.request("iface.enable", {"name": "Link"}, 30)
        except (OSError, ConnectionError):
            r = None
        if r is not None:                                           # refused beforehand is as good
            self.assertFalse(r["ok"])
            self.alive(n)
        else:
            self.assertIsNotNone(kit.wait_for(lambda: n.proc.poll() is not None or None, 10))
            n.stop(kill=True)
            n.start()
        self.assert_off(n)
        self.assertEqual(self.state(n, "Other"), (True, False, True))

    def configured(self, *sections):
        n = self.node()
        with open(os.path.join(n.cfg, "config"), "a") as f:
            for name, port, outgoing in sections:
                f.write("\n  [[%s]]\n    type = TCPServerInterface\n    enabled = yes\n    outgoing = %s\n"
                        "    listen_ip = 127.0.0.1\n    listen_port = %d\n" % (name, outgoing, port))
        return n

    def test_08_start_with_a_port_in_use(self):
        port, good = self.hold(), kit.free_port()
        n = self.configured(("Link", port, "True"), ("Good", good, "False"))
        try:
            n.start()
        except (RuntimeError, OSError) as e:
            self.fail("the bridge did not start: %s" % str(e)[-2000:])
        self.alive(n)
        i = n.iface("Link")
        self.assertEqual((i["enabled"], i["outgoing"], i["online"]), (True, True, False))   # the stored choice is kept
        self.assertIn(str(port), i["error"])
        self.assertEqual(self.state(n, "Good"), (True, False, True))
        self.ok(n, "iface.outgoing", {"name": "Link", "outgoing": False})                  # not up: only stored
        self.assertEqual(self.state(n), (True, False, False))
        self.socks.pop().close()
        self.ok(n, "iface.enable", {"name": "Link"})
        self.assertEqual(self.state(n), (True, False, True))
        self.assertIsNone(n.iface("Link")["error"])

    def test_09_start_with_one_port_twice(self):
        port = kit.free_port()
        n = self.configured(("First", port, "False"), ("Second", port, "False"))
        try:
            n.start()
        except (RuntimeError, OSError) as e:
            self.fail("the bridge did not start: %s" % str(e)[-2000:])
        self.assertEqual(self.state(n, "First"), (True, False, True))
        self.assertEqual(self.state(n, "Second"), (True, False, False))
        self.assertTrue(n.iface("Second")["error"])


if __name__ == "__main__":
    unittest.main()
