# SPDX-License-Identifier: MIT
"""The bridge process: RNS shared instance + LXMF router + the verbs of protocol 1 (docs/dev/reticulum-bridge.md).

Transmit rules (D8): interfaces the bridge writes start with enabled = no and outgoing = False; iface.enable and
iface.outgoing are the only switches. The LXMF router is started with the deck's identity but never announces by itself (PC test: no
announce or path request bytes). Phase P2 (messenger.py, store.py, alerts.py): contacts, the heard list and direct
messages; the verbs that transmit are announce, messages.send and messages.retry, and all three refuse (no_transmit)
while no interface that is up may transmit.

Connections are changed while RNS runs (0.3.7), and RNS ends the process when it cannot create an interface. So the
bridge looks first (preflight.py), keeps its sockets out of RNS's forked workers (forkguard.py), takes a connection
down and checks that it is gone before it brings it up again, and at the next start leaves one off whose creation ended
the process. A request that cannot bring a connection up leaves it switched off.
"""
import base64
import collections
import json
import os
import signal
import sys
import threading
import time

from . import PROTOCOL, BridgeError, __version__, forkguard, options, portlock, preflight, rnsconfig
from . import messenger as msgmod
from . import store as storemod
from .server import AlreadyRunning, RunDir, Server

RECENT = 64
PATHS_MAX = 256
STAT_KEYS = {"status", "rxb", "txb", "arxb", "atxb", "prxb", "ptxb", "bitrate", "clients", "rssi", "snr",
             "signal_quality", "held_announces", "txdrp"}
STAT_PREFIXES = ("noise", "interference", "airtime", "channel_load", "battery", "cpu_", "mem_")
LOCAL_TYPES = ("LocalServerInterface", "LocalClientInterface")
NAME_MAX = 64
DOWN_TRIES, DOWN_STEP = 12, 0.25      # how often, and how far apart, a connection is looked for after it was taken down
EXIT_RESTART = 75                     # not clean: the unit's Restart=on-failure starts the bridge again


def log(msg):
    sys.stderr.write("[reticulum] %s\n" % msg)
    sys.stderr.flush()


def as_bool(v, default):
    if v is None:
        return default
    return v if isinstance(v, bool) else str(v).strip().lower() in ("yes", "true", "on", "1", "y")


def param_bool(p, key, default=None):
    v = p.get(key, default)
    if not isinstance(v, bool):
        raise BridgeError("invalid", "%s must be true or false" % key, field=key)
    return v


def _scalar(v):
    if isinstance(v, bytes):
        return v.hex()
    return v if isinstance(v, (int, float, str, bool, type(None))) else str(v)


def set_process_name(name=b"reticulum"):
    """comm shows in other apps' "used by" messages (Mesh Hop reads /proc/<pid>/comm)."""
    try:
        import ctypes
        ctypes.CDLL(None).prctl(15, name, 0, 0, 0)         # PR_SET_NAME
    except Exception:
        pass


class _Announces:
    aspect_filter = None                                  # every announce RNS accepts

    def __init__(self, bridge):
        self.bridge = bridge

    def received_announce(self, destination_hash, announced_identity, app_data):
        self.bridge.heard(destination_hash, announced_identity, app_data)


class Bridge:
    def __init__(self, config_dir, data_dir, run_dir, use_lxmf=True):
        self.config_dir = config_dir
        self.config_path = os.path.join(config_dir, "config")
        self.data_dir = data_dir
        self.run_dir = RunDir(run_dir)
        self.use_lxmf = use_lxmf
        self.locks = portlock.PortLocks()
        self.errors = {}                                  # interface -> why it is not up (busy port, failed attach)
        self.mutex = threading.Lock()                     # one configuration change at a time
        self.state_lock = threading.Lock()
        self.recent = collections.deque(maxlen=RECENT)
        self.RNS = self.LXMF = self.rns = self.router = self.dest = self.identity = None
        self.mode, self.started, self.server, self.last_state = None, time.time(), None, None
        self.log = log
        self.msgr = None
        self.warming = False                              # the announcement stamp is being prepared (once per run)
        self.unsafe = []                                  # listen-only connections of a kind that cannot be, and cannot be edited
        self.restart = False                              # end with EXIT_RESTART (_stuck)
        self.verbs = {"hello": self.v_hello, "status": self.v_status, "ifaces": self.v_ifaces,
                      "iface.types": self.v_types, "iface.add": self.v_add, "iface.edit": self.v_edit,
                      "iface.remove": self.v_remove, "iface.enable": self.v_enable,
                      "iface.outgoing": self.v_outgoing, "announces.subscribe": self.v_subscribe,
                      "paths": self.v_paths, "announce": self.v_announce, "identity.info": self.v_identity,
                      "identity.export": self.v_export, "identity.name": self.v_name,
                      "service.stop": self.v_stop, "notices.take": self.v_notices, "messages.subscribe": self.v_msg_subscribe,
                      "messages.limits": self._mv("v_limits"), "messages.conversations": self._mv("v_conversations"),
                      "messages.history": self._mv("v_history"), "messages.send": self._mv("v_send"),
                      "messages.retry": self._mv("v_retry"),
                      "messages.delete_conversation": self._mv("v_delete_conversation"),
                      "messages.mark_read": self._mv("v_mark_read"), "contacts.list": self._mv("v_contacts_list"),
                      "contacts.add": self._mv("v_contacts_add"), "contacts.rename": self._mv("v_contacts_rename"),
                      "contacts.remove": self._mv("v_contacts_remove"), "heard.list": self._mv("v_heard_list"),
                      "settings.get": self._mv("v_settings_get"), "settings.set": self._mv("v_settings_set")}

    # --- life cycle ---
    def run(self):
        try:
            self.start()
        except AlreadyRunning as e:
            log("already running (pid %s)" % e)
            return 3
        except BridgeError as e:
            log("cannot start: %s" % e.message)
            self.run_dir.cleanup()
            return 1
        try:
            self.server.serve()
        except Exception:
            import traceback
            log("server loop failed:\n" + traceback.format_exc())
        finally:
            self.shutdown()
        return 0

    def start(self):
        os.umask(0o077)
        set_process_name()
        if self.run_dir.claim():
            log("removed a stale socket")
        if rnsconfig.ensure_first_run(self.config_dir):
            log("no configuration found: wrote a first one to %s (every interface off)" % self.config_path)
        self._recover()
        self._normalize_listen_only(running=False)               # before RNS reads the file: nothing attaches that must not
        held = self._hold_back()
        unsafe = list(self.unsafe)
        busy = {}
        for name, sec in rnsconfig.interfaces(rnsconfig.read(self.config_path)).items():
            if self._enabled(sec) and self._lockable(sec):
                try:
                    self.locks.acquire(name, sec["port"])      # before RNS opens the port (report 4.4)
                except BridgeError as e:
                    busy[name] = e.message
        forkguard.install()                                # before RNS can fork
        import RNS                                         # lazy: only the daemon pays for it
        self.RNS = RNS
        try:
            self.rns = RNS.Reticulum(configdir=self.config_dir)
        finally:
            self._give_back(held)
        self.mode = "client" if getattr(self.rns, "is_connected_to_shared_instance", False) else "master"
        if self.mode == "client":                          # another program owns the interfaces and their ports
            self.locks.release_all()
            busy, held = {}, {}
        for name, (_, why) in held.items():
            self.errors[name] = why
            log("%s left down: %s" % (name, why))
        for name, why in busy.items():
            self.errors[name] = why
            self._call("detach_interface", name)
            log("%s left down: %s" % (name, why))
        for name in unsafe:                                # could not be switched off in the file: keep it down anyway
            self.errors[name] = "This kind cannot only listen. Remove the connection and add it again."
            self._call("detach_interface", name)
        if self.use_lxmf:
            try:
                self._start_lxmf()
            except BridgeError as e:
                log("LXMF not started: %s" % e.message)
        if self.router:
            try:
                self.msgr = msgmod.Messenger(
                    self, storemod.Store(os.path.join(self.data_dir, "messages.db"), log=log),
                    msgmod.Settings(os.path.join(self.data_dir, "settings.json"), log))
            except Exception as e:                           # a store that cannot be opened must not stop the bridge
                log("messages are off: %s: %s" % (type(e).__name__, e))
        RNS.Transport.register_announce_handler(_Announces(self))
        self.warm_stamp()
        self.server = Server(self.run_dir, self.dispatch, log, tick=self.tick)
        self.server.listen()
        for sig in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):   # after RNS, which sets its own handlers
            signal.signal(sig, lambda *_: self.server.request_stop())
        self.refresh_state()
        log("ready: %s instance, config %s, RNS %s, LXMF %s" % (
            self.mode, self.config_dir, RNS.__version__, self.LXMF.__version__ if self.router else "off"))

    def _start_lxmf(self):
        import LXMF
        self.LXMF = LXMF
        os.makedirs(self.data_dir, mode=0o700, exist_ok=True)
        path = os.path.join(self.data_dir, "identity")
        if os.path.exists(path):
            self.identity = self.RNS.Identity.from_file(path)
            if self.identity is None:
                raise BridgeError("identity", "%s is not a valid identity file (left as it is)" % path)
        else:
            self.identity = self.RNS.Identity()
            tmp = path + ".tmp"
            self.identity.to_file(tmp)
            os.chmod(tmp, 0o600)
            os.replace(tmp, path)
            log("created the deck identity in %s" % path)
        self.router = LXMF.LXMRouter(identity=self.identity, storagepath=os.path.join(self.data_dir, "lxmf"))
        self.dest = self.router.register_delivery_identity(self.identity, display_name=self._display_name())

    def shutdown(self):
        log("stopping")
        if self.msgr:
            self.msgr.close()
        if self.router:
            try:
                self.router.exit_handler()
            except Exception as e:
                log("LXMF exit: %s" % e)
        self.locks.release_all()
        self.run_dir.cleanup()
        if self.restart:
            sys.stdout.flush()
            os._exit(EXIT_RESTART)                          # RNS's exit handler would end with status 0: no restart
        if self.rns:
            self.RNS.Reticulum.exit_handler()              # persists RNS's tables; ends the process (status 0)

    def tick(self):
        if self._normalize_listen_only(running=True):
            self._changed()
        self.refresh_state()
        if self.msgr:
            self.msgr.tick()

    def _mv(self, name):
        """A messaging verb: refused while the router or the store is not running."""
        def verb(p, c):
            if self.msgr is None:
                raise BridgeError("lxmf_off", "messaging is not running (LXMF or the message store failed to start: "
                                  "see the bridge log)")
            return getattr(self.msgr, name)(p, c)
        return verb

    def senders(self, need_online=True):
        """Interfaces that are enabled, online and allowed to transmit; refuses when there is none (D8)."""
        senders = [i["name"] for i in self._ifaces() if i["enabled"] and i["outgoing"] and (i["online"] or not need_online)]
        if not senders:
            raise BridgeError("no_transmit", "no interface that is up may transmit: switch one on and allow it to "
                              "transmit first (iface.outgoing)")
        return senders

    def dispatch(self, verb, params, client):
        fn = self.verbs.get(verb)
        if not fn:
            raise BridgeError("unknown_verb", "unknown verb %r" % verb)
        return fn(params, client)

    # --- kinds of connection that have no listen-only state (owner decision 2026-11-25) ---
    def _normalize_listen_only(self, running):
        """A connection of a kind with no listen-only state (AutoInterface: it multicasts discovery packets whatever
        `outgoing` says) that is on but not allowed to send is switched off, in the file and, when `running`, in RNS, and
        the user is told once (notices.take). Nothing transmits for it from then on. Returns the names switched off."""
        if running and self.mode == "client":               # another program owns the interfaces: its owner decides
            return []
        changed = []
        try:
            with self.mutex:
                text = rnsconfig.read(self.config_path)
                for name, sec in rnsconfig.interfaces(text).items():
                    t = sec.get("type")
                    if options.listen_only_of(t) != "none" or not self._enabled(sec) or as_bool(sec.get("outgoing"), True):
                        continue
                    edits = {"enabled": "no"}
                    if "interface_enabled" in sec:
                        edits["interface_enabled"] = "no"
                    try:
                        text = rnsconfig.edit_section(text, name, edits)
                    except BridgeError as e:
                        log("%r is on and listen only, which is not possible for its kind, and cannot be edited here: %s" % (
                            name, e.message))
                        if name not in self.unsafe:
                            self.unsafe.append(name)
                        continue
                    changed.append((name, t))
                if changed:
                    self._write(text)
        except Exception as e:                              # an unreadable file is RNS's to report, not ours
            log("listen-only check: %s: %s" % (type(e).__name__, e))
            return []
        for name, t in changed:
            if running:
                if not self._bring_down(name):               # the config says off already: a new process applies it
                    self._restart("%r could not be taken down" % name)
                self.locks.release(name)
            self.errors.pop(name, None)
            log("interface %r (%s) was on and listen only: that is not possible for its kind (it still sends discovery "
                "packets), so it was switched off" % (name, t))
            self._add_notice({"kind": "listen_only_removed", "name": name, "type": t})
        return [n for n, _ in changed]

    # --- taking connections down and up (RNS ends the process when it cannot create one) ---
    def _off(self, sec, **more):
        """The edits that switch a section off whichever of RNS's two keys it uses."""
        edits = {"enabled": "no"}
        if "interface_enabled" in sec:
            edits["interface_enabled"] = "no"
        edits.update(more)
        return edits

    def _hold_back(self):
        """Before RNS reads the file: a connection that is on and cannot come up is switched off for the length of RNS's
        start. {name: (the lines to put back, why)}."""
        held, claimed = {}, []
        try:
            sections = rnsconfig.interfaces(rnsconfig.read(self.config_path))
        except BridgeError:
            return held                                     # RNS reports an unreadable file
        for name, sec in sections.items():
            if not (self._enabled(sec) or as_bool(sec.get("interface_enabled"), False)):
                continue
            try:
                missing = options.missing_required(sec.get("type"), sec)
                if missing:
                    raise BridgeError("incomplete", "Still to set: %s." % ", ".join(missing).replace("_", " "))
                preflight.check(sec, claimed=claimed)
            except Exception as e:
                why = getattr(e, "message", None)
                if why is None:
                    log("%r cannot come up: %s: %s" % (name, type(e).__name__, e))
                    why = "This connection cannot start. Check its settings and device."
                try:
                    self._write(rnsconfig.edit_section(rnsconfig.read(self.config_path), name, self._off(sec)))
                except BridgeError as w:
                    log("%r cannot come up (%s) and cannot be edited here: %s" % (name, why, w.message))
                    continue
                held[name] = ({k: sec[k] for k in ("enabled", "interface_enabled") if k in sec}, why)
        return held

    def _give_back(self, held):
        """After RNS has read the file: the user's choice stays stored; the connection stays down."""
        for name, (lines, _) in held.items():
            try:
                self._write(rnsconfig.edit_section(rnsconfig.read(self.config_path), name, lines))
            except BridgeError as e:
                log("%r stays switched off in the configuration: %s" % (name, e.message))

    def _marker(self):
        return os.path.join(self.data_dir, "attaching")

    def _mark(self, name):
        """The connection RNS is creating right now, on disk: if that ends the process, _recover finds it."""
        try:
            if name is None:
                os.unlink(self._marker())
                return
            os.makedirs(self.data_dir, mode=0o700, exist_ok=True)
            with open(self._marker(), "w", encoding="utf-8") as f:
                f.write(name)
                f.flush()
                os.fsync(f.fileno())
        except OSError as e:
            log("start mark: %s" % e.strerror)

    def _recover(self):
        """At start: the bridge ended while it was bringing a connection up. That one is switched off, so that the same
        error does not end every later start."""
        try:
            with open(self._marker(), encoding="utf-8") as f:
                name = f.read()
        except (OSError, ValueError):
            return
        try:
            sec = rnsconfig.interfaces(rnsconfig.read(self.config_path)).get(name)
            if sec is not None:
                self._write(rnsconfig.edit_section(rnsconfig.read(self.config_path), name, self._off(sec)))
                log("%r was switched off: the service ended while bringing it up" % name)
        except BridgeError as e:
            log("%r ended the service while coming up and cannot be switched off here: %s" % (name, e.message))
        self._mark(None)

    def _live(self):
        """RNS's running interfaces, or None when it cannot say."""
        try:
            raw = self.rns.get_interface_stats()
            return [i for i in raw["interfaces"] if i.get("type") not in LOCAL_TYPES]
        except Exception as e:
            log("interface statistics: %s" % e)
            return None

    def _present(self, name):
        live = self._live()
        return live is None or any(i.get("short_name") == name and not i.get("parent_interface_name") for i in live)

    def _bring_down(self, name):
        """Takes the connection and everything it spawned out of RNS. True only when RNS shows none of it any more, twice
        in a row: a client that connected while a listening connection went away can outlive it, still allowed to send."""
        parents, clean = set(), 0
        with forkguard.GATE:
            configured = set(rnsconfig.interfaces(rnsconfig.read(self.config_path)))
            for attempt in range(DOWN_TRIES):
                if attempt:
                    time.sleep(DOWN_STEP)
                live = self._live()
                if live is None:
                    clean = 0
                    continue
                own = [i for i in live if i.get("short_name") == name and not i.get("parent_interface_name")]
                parents.update(i["hash"] for i in own if i.get("hash") is not None)
                left = [i for i in live if i.get("parent_interface_hash") in parents] if parents else []
                if not own and not left:
                    clean += 1
                    if clean == 2:
                        return True
                    continue
                clean = 0
                if own:
                    self._call("detach_interface", name)    # its clients go with it; look again
                    continue
                for child in {i.get("short_name") for i in left} - configured:
                    self._call("detach_interface", child)
        return False

    def _restart(self, why):
        log("%s: the service ends so that it starts again without it" % why)
        self.restart = True
        if self.server:
            t = threading.Timer(0.5, self.server.request_stop)  # after the answer has gone out
            t.daemon = True
            t.start()

    def _stuck(self, name):
        """RNS did not take a connection down (an I2P one, interface management switched off by hand, ...). The file
        already says what was asked; a new process applies it."""
        if self.mode != "master":
            raise BridgeError("not_applied", "Another program on this deck runs the connections and did not make this "
                              "change. Close that program, then try again.")
        self._restart("%r could not be taken down" % name)
        raise BridgeError("restarting", "This change could not be made while the service runs. The service is stopping "
                          "to apply it and starts again.")

    def _bring_up(self, name, sec, off):
        """Creates the connection of section `sec` (already written). When it cannot come up: the section gets the edits
        `off` (switched off), nothing of it runs, and the request fails."""
        with forkguard.GATE:
            try:
                if self._present(name) and not self._bring_down(name):
                    raise BridgeError("attach_failed", "%s could not be restarted. Restart the deck, then try again." % name)
                preflight.check(sec)
                self._mark(name)
                up = self._call("attach_interface", name) and self._present(name)
                self._mark(None)
                if not up:
                    raise BridgeError("attach_failed", "%s could not start. Check its settings and device." % name)
            except Exception as e:
                if not isinstance(e, BridgeError):
                    log("%r did not come up: %s: %s" % (name, type(e).__name__, e))
                    e = BridgeError("attach_failed", "%s could not start. Check its settings and device." % name)
                self.errors.pop(name, None)
                down = self._bring_down(name)                  # first: also when the file cannot be written
                self._write(rnsconfig.edit_section(rnsconfig.read(self.config_path), name, off))
                self.locks.release(name)
                log("%r did not come up and was switched off: %s" % (name, e.message))
                if not down:
                    self._stuck(name)
                raise BridgeError(e.code, "%s The connection is switched off." % e.message, **e.extra)

    def _write_or_stop(self, text, name):
        """A change that allows less: when it cannot be stored, the connection is taken down all the same."""
        try:
            self._write(text)
        except BridgeError as e:
            down = self._bring_down(name)
            raise BridgeError(e.code, "%s %s" % (e.message, "The connection is stopped until the service starts again."
                                                 if down else "The connection could not be stopped: stop the service."))

    def _reload(self, name, sec, off):
        """A running connection again with its new section; False when it is not running (the change is only stored)."""
        with forkguard.GATE:
            if not self._present(name):
                return False
            if not self._bring_down(name):
                self._stuck(name)
            self._bring_up(name, sec, off)
            self.errors.pop(name, None)
            return True

    def _notices_path(self):
        return os.path.join(self.data_dir, "notices.json")

    def _read_notices(self):
        try:
            with open(self._notices_path(), encoding="utf-8") as f:
                v = json.load(f)
            return v if isinstance(v, list) else []
        except (OSError, ValueError):
            return []

    def _add_notice(self, notice):
        try:
            os.makedirs(self.data_dir, mode=0o700, exist_ok=True)
            items = [n for n in self._read_notices() if (n.get("kind"), n.get("name")) != (notice["kind"], notice["name"])]
            items.append(dict(notice, time=int(time.time())))
            path = self._notices_path()
            with open(path + ".tmp", "w", encoding="utf-8") as f:
                json.dump(items[-20:], f)
            os.replace(path + ".tmp", path)
        except OSError as e:
            log("cannot keep a notice: %s" % e.strerror)

    def v_notices(self, p, c):
        """Things the user has to be told once (a connection that was switched off at start, see _normalize_listen_only):
        returned and forgotten."""
        items = self._read_notices()
        try:
            os.unlink(self._notices_path())
        except OSError:
            pass
        return {"notices": items}

    # --- the announcement stamp (RNS 1.6 proof of work; see docs section 4) ---
    def warm_stamp(self):
        """RNS 1.6.1 attaches a proof of work (cost 25: about 30 s of one PC core, about 2 minutes of four workers on a Pi
        3A+) to the first announcement of a destination and keeps it on disk. Without it, the first answer to a stranger who
        asks for this deck's address waits for it, and the stranger's first message fails. So when a connection may send,
        once per run, the stamp is made in the background at the service's low priority (instant when one is on disk).
        Turning stamps off is not an option: nodes that enforce them drop unstamped announcements (section 4)."""
        if self.warming or not self.dest or not self.RNS:
            return
        try:
            if not self.RNS.Transport.STAMP_DESTINATIONS or not hasattr(self.dest, "_await_stamp"):
                return
            if not any(i["enabled"] and i["outgoing"] for i in self._ifaces()):
                return
        except Exception as e:
            log("stamp: %s: %s" % (type(e).__name__, e))
            return
        self.warming = True

        def work():
            t0 = time.time()
            try:
                ok = self.dest._await_stamp()
                log("announcement stamp %s in %.1f s" % ("ready" if ok else "not made", time.time() - t0))
            except Exception as e:
                log("announcement stamp failed: %s: %s" % (type(e).__name__, e))
        threading.Thread(target=work, name="stamp-warm", daemon=True).start()

    # --- helpers ---
    def _enabled(self, sec):
        return as_bool(sec.get("enabled", sec.get("interface_enabled")), False)

    def _lockable(self, sec):
        return sec.get("type") in options.PORT_LOCK_TYPES and portlock.is_device(sec.get("port"))

    def _call(self, method, name):
        try:
            return bool(getattr(self.rns, method)(name))
        except Exception as e:
            log("%s(%s): %s" % (method, name, e))
            return False

    def _display_name(self):
        try:
            with open(os.path.join(self.data_dir, "display_name"), encoding="utf-8") as f:
                return f.read().strip() or None
        except OSError:
            return None

    def _section(self, name):
        text = rnsconfig.read(self.config_path)
        sec = rnsconfig.interfaces(text).get(name)
        if sec is None:
            raise BridgeError("not_found", "no interface named %r" % name)
        return text, sec

    def _write(self, text):
        try:
            rnsconfig.write_atomic(self.config_path, text)
        except OSError as e:
            raise BridgeError("config_error", "cannot write %s: %s" % (self.config_path, e.strerror))

    def _stats(self):
        try:
            raw = self.rns.get_interface_stats() or {}
        except Exception as e:
            log("interface statistics: %s" % e)
            return {}
        out = {}
        for i in raw.get("interfaces", []):
            if i.get("parent_interface_name") or i.get("type") in LOCAL_TYPES:
                continue
            out[i.get("short_name") or i.get("name")] = {
                k: v for k, v in i.items()
                if (k in STAT_KEYS or k.startswith(STAT_PREFIXES)) and isinstance(v, (int, float, str, bool, type(None)))}
        return out

    def _ifaces(self):
        stats = self._stats()
        secret = {o["name"] for o in options.COMMON if o.get("secret")}
        out = []
        for name, sec in rnsconfig.interfaces(rnsconfig.read(self.config_path)).items():
            t = sec.get("type")
            st = stats.get(name)
            out.append({
                "name": name, "type": t, "enabled": self._enabled(sec), "outgoing": as_bool(sec.get("outgoing"), True),
                "listen_only": options.listen_only_of(t),
                "online": bool(st and st.get("status")), "stats": st,
                "options": {k: v for k, v in sec.items() if k not in secret and k not in options.SWITCHES
                            and k not in ("type", "interface_enabled") and not isinstance(v, dict)},
                "secrets_set": sorted(k for k in secret if k in sec),
                "subsections": [k for k, v in sec.items() if isinstance(v, dict)],
                "supported": t in options.TYPES and t not in options.UNSUPPORTED,
                "missing": options.missing_required(t, sec),
                "lock": ("held" if name in self.locks.held else "not held") if self._lockable(sec) else None,
                "error": self.errors.get(name)})
        return out

    def _entry(self, name):
        return next((i for i in self._ifaces() if i["name"] == name), None)

    def _changed(self):
        self.refresh_state()
        if self.server:
            self.server.post_event("ifaces_changed", {})
        if self.msgr:
            self.msgr.connections_changed()
        self.warm_stamp()

    def _changed_after_failure(self):
        """A request failed after it changed something: tell the clients; its own error is what they get."""
        try:
            self._changed()
        except Exception as e:
            log("after a failed change: %s: %s" % (type(e).__name__, e))

    def refresh_state(self):
        """bridge.state beside the socket; rewritten only when a value changed (tick every 15 s and after changes)."""
        with self.state_lock:
            up = [i["name"] for i in self._ifaces() if i["online"]]
            state = {"pid": os.getpid(), "state": "up", "bridge": __version__, "protocol": PROTOCOL,
                     "rns": self.RNS.__version__, "lxmf": self.LXMF.__version__ if self.router else "off",
                     "mode": self.mode, "config_dir": self.config_dir,
                     "identity": self.identity.hash.hex() if self.identity else "",
                     "lxmf_address": self.dest.hash.hex() if self.dest else "",
                     "unread": self.msgr.db.unread_total() if self.msgr else 0, "ifaces_up": len(up), "ifaces_up_names": ";".join(n.replace(";", ",") for n in up),
                     "started": int(self.started)}
            if state != self.last_state:
                self.run_dir.write_state(state)
                self.last_state = state

    def heard(self, destination_hash, identity, app_data):
        """Announce handler (an RNS thread): kept in a bounded list and sent to subscribed clients."""
        RNS = self.RNS
        kind, name = "other", None
        try:
            if identity is not None:
                for k, aspects in (("lxmf", ("lxmf", "delivery")), ("lxmf_propagation", ("lxmf", "propagation")),
                                   ("nomadnet_node", ("nomadnetwork", "node"))):
                    if RNS.Destination.hash(identity, *aspects) == destination_hash:
                        kind = k
                        break
            if kind == "lxmf" and self.LXMF and app_data:
                name = self.LXMF.display_name_from_app_data(app_data)
            elif kind == "nomadnet_node" and app_data:
                name = app_data.decode("utf-8")
        except Exception:
            name = None
        hops = RNS.Transport.hops_to(destination_hash)
        iface = RNS.Transport.next_hop_interface(destination_hash)
        event = {"time": round(time.time(), 3), "destination": destination_hash.hex(),
                 "identity": identity.hash.hex() if identity is not None else None, "kind": kind,
                 "name": name if isinstance(name, str) else None,
                 "hops": None if hops == RNS.Transport.PATHFINDER_M else hops,
                 "interface": msgmod.iface_name(iface)}
        self.recent.append(event)
        if self.server:
            self.server.post_event("announce", event)
        if self.msgr:
            try:
                self.msgr.on_heard(event)
            except Exception as e:
                log("heard list: %s: %s" % (type(e).__name__, e))

    # --- verbs ---
    def v_hello(self, p, c):
        return {"bridge": __version__, "protocol": PROTOCOL, "rns": self.RNS.__version__,
                "lxmf": self.LXMF.__version__ if self.router else None, "verbs": sorted(self.verbs)}

    def v_status(self, p, c):
        ifs = self._ifaces()
        return {"pid": os.getpid(), "state": "up", "bridge": __version__, "protocol": PROTOCOL,
                "rns": self.RNS.__version__, "lxmf": self.LXMF.__version__ if self.router else None,
                "mode": self.mode, "transport": bool(self.RNS.Reticulum.transport_enabled()),
                "config_dir": self.config_dir, "identity_hash": self.identity.hash.hex() if self.identity else None,
                "lxmf_address": self.dest.hash.hex() if self.dest else None, "display_name": self._display_name(),
                "interfaces_total": len(ifs), "interfaces_up": [i["name"] for i in ifs if i["online"]],
                "uptime": int(time.time() - self.started),
                "unread": self.msgr.db.unread_total() if self.msgr else 0,
                "alerts": bool(self.msgr and self.msgr.settings.values.get("alerts"))}

    def v_ifaces(self, p, c):
        return {"interfaces": self._ifaces()}

    def v_types(self, p, c):
        return options.type_list()

    def v_add(self, p, c):
        name, t = options.check_name(p.get("name")), p.get("type")
        values = options.validate(t, p.get("options") or {})
        options.check_pairs(t, values)
        items = [("type", t), ("enabled", "no"), ("outgoing", "False")]       # D8: written off, never on
        items += [(k, v) for k, v in values.items() if v is not None]
        with self.mutex:
            self._write(rnsconfig.add_section(rnsconfig.read(self.config_path), name, items))
        log("added interface %r (%s), off" % (name, t))
        self._changed()
        return self._entry(name)

    def v_edit(self, p, c):
        name = p.get("name")
        with self.mutex:
            text, sec = self._section(name)
            t = sec.get("type")
            changes = options.validate(t, p.get("options") or {})
            merged = dict(sec, **changes)
            options.check_pairs(t, merged)
            on = self._enabled(sec)
            if on and options.missing_required(t, merged):
                raise BridgeError("incomplete", "switch the interface off before emptying %s" % ", ".join(
                    options.missing_required(t, merged)))
            new = rnsconfig.edit_section(text, name, changes)
            after = rnsconfig.interfaces(new)[name]
            if on and self.mode == "master" and self._lockable(after):
                self.locks.acquire(name, after["port"])              # a new port is locked before the write
            elif not self._lockable(after):
                self.locks.release(name)
            self._write(new)
            try:
                reloaded = self._reload(name, after, self._off(after)) if on else None
            except BridgeError:
                self._changed_after_failure()
                raise
        log("edited interface %r" % name)
        self._changed()
        return dict(self._entry(name), reloaded=reloaded)

    def v_remove(self, p, c):
        name = p.get("name")
        with self.mutex:
            text, sec = self._section(name)
            self._write(rnsconfig.remove_section(text, name))
            self.errors.pop(name, None)
            try:
                if (self._enabled(sec) or self._present(name)) and not self._bring_down(name):
                    self._stuck(name)
            finally:
                self.locks.release(name)
        log("removed interface %r" % name)
        self._changed()
        return {"removed": name}

    def v_enable(self, p, c):
        name, on = p.get("name"), param_bool(p, "enabled", True)
        with self.mutex:
            text, sec = self._section(name)
            t = sec.get("type")
            if on:
                missing = options.missing_required(t, sec)
                if missing:
                    raise BridgeError("incomplete", "fill in first: %s" % ", ".join(missing), missing=missing)
                if self._enabled(sec) and name in self._stats():
                    return self._entry(name)
                edits = {"enabled": "yes"}
                if options.listen_only_of(t) == "none":
                    # no listen-only state: switching it on lets the deck send, so the caller must say the user agreed
                    if p.get("allow_sending") is not True:
                        raise BridgeError("confirm", "this kind of connection sends as soon as it is on (it has no "
                                          "listen-only state): send allow_sending: true once the user agreed",
                                          field="allow_sending")
                    edits["outgoing"] = "True"
                if self.mode == "master" and self._lockable(sec):
                    self.locks.acquire(name, sec["port"])          # raises busy: nothing written
                new = rnsconfig.edit_section(text, name, edits)
                self._write(new)                                   # the section first, then attach
                after = rnsconfig.interfaces(new)[name]
                try:
                    self._bring_up(name, after, self._off(after))
                except BridgeError:
                    self._changed_after_failure()
                    raise
            else:
                self._write_or_stop(rnsconfig.edit_section(text, name, self._off(sec)), name)
                try:
                    if not self._bring_down(name):
                        self._stuck(name)
                finally:
                    self.locks.release(name)
            self.errors.pop(name, None)
        log("interface %r switched %s" % (name, "on" if on else "off"))
        self._changed()
        return self._entry(name)

    def v_outgoing(self, p, c):
        name, on = p.get("name"), param_bool(p, "outgoing")
        with self.mutex:
            text, sec = self._section(name)
            if not on and options.listen_only_of(sec.get("type")) == "none":
                raise BridgeError("invalid", "%s has no listen-only state (it sends discovery packets whatever the switch "
                                  "says): switch it off instead (iface.enable)" % sec.get("type"), field="outgoing")
            new = rnsconfig.edit_section(text, name, {"outgoing": "True" if on else "False"})
            if on:
                self._write(new)
            else:
                self._write_or_stop(new, name)
            reloaded = None
            if self._enabled(sec):
                after = rnsconfig.interfaces(new)[name]
                try:                       # a failure leaves it off and not allowed to send, whatever was asked
                    reloaded = self._reload(name, after, self._off(after, outgoing="False"))
                except BridgeError:
                    self._changed_after_failure()
                    raise
        log("interface %r may %stransmit" % (name, "" if on else "not "))
        self._changed()
        return dict(self._entry(name), reloaded=reloaded)

    def v_subscribe(self, p, c):
        c.subscribed = param_bool(p, "on", True)
        return {"subscribed": c.subscribed, "recent": list(self.recent)}

    def v_msg_subscribe(self, p, c):
        c.msg_subscribed = param_bool(p, "on", True)
        return {"subscribed": c.msg_subscribed, "unread_total": self.msgr.db.unread_total() if self.msgr else 0}

    def v_paths(self, p, c):
        table = self.rns.get_path_table(max_hops=p.get("max_hops")) or []
        return {"count": len(table), "paths": [{k: _scalar(v) for k, v in e.items()} for e in table[:PATHS_MAX]]}

    def v_announce(self, p, c):
        if not self.router:
            raise BridgeError("lxmf_off", "the LXMF router is not running (see the bridge log)")
        name = p.get("display_name")
        if name is not None:
            if not isinstance(name, str) or not name.strip() or len(name) > NAME_MAX or any(
                    ord(ch) < 32 for ch in name):
                raise BridgeError("invalid", "display_name: 1-%d characters, no control characters" % NAME_MAX,
                                  field="display_name")
            name = name.strip()
        name = name or self._display_name()
        if not name:
            raise BridgeError("no_display_name", "set a display name first: announces carry it (D12)")
        senders = self.senders()
        if name != self._display_name():
            path = os.path.join(self.data_dir, "display_name")
            with open(path + ".tmp", "w", encoding="utf-8") as f:
                f.write(name + "\n")
            os.replace(path + ".tmp", path)
        self.dest.display_name = name
        self.router.announce(self.dest.hash)
        log("announced %s on request via %s" % (self.dest.hash.hex(), ", ".join(senders)))
        return {"announced": True, "lxmf_address": self.dest.hash.hex(), "display_name": name, "via": senders}

    def v_identity(self, p, c):
        if not self.identity:
            raise BridgeError("lxmf_off", "no identity loaded (LXMF is off)")
        return {"identity_hash": self.identity.hash.hex(), "lxmf_address": self.dest.hash.hex(),
                "display_name": self._display_name(), "identity_file": os.path.join(self.data_dir, "identity")}

    def v_export(self, p, c):
        if not self.identity:
            raise BridgeError("lxmf_off", "no identity loaded (LXMF is off)")
        if p.get("confirm") is not True:
            raise BridgeError("confirm", "the key gives full control of this identity: send confirm: true")
        log("identity exported on request (the key is not logged)")
        return {"identity_hash": self.identity.hash.hex(), "format": "base32",
                "key": base64.b32encode(self.identity.get_private_key()).decode()}

    def v_name(self, p, c):
        """Get (no `name` param) or set the display name; never transmits (only `announce` sends it, D12)."""
        if "name" not in p:
            return {"display_name": self._display_name()}
        name = p["name"]
        if name is None or name == "":
            name = None                                   # clear
        else:
            if not isinstance(name, str) or not name.strip() or len(name.strip()) > NAME_MAX or any(
                    ord(ch) < 32 or ord(ch) == 127 for ch in name):
                raise BridgeError("invalid", "name: 1-%d characters, no control characters" % NAME_MAX, field="name")
            name = name.strip()
        path = os.path.join(self.data_dir, "display_name")
        try:
            if name is None:
                if os.path.exists(path):
                    os.unlink(path)
            else:
                os.makedirs(self.data_dir, mode=0o700, exist_ok=True)
                with open(path + ".tmp", "w", encoding="utf-8") as f:
                    f.write(name + "\n")
                os.replace(path + ".tmp", path)
        except OSError as e:
            raise BridgeError("config_error", "cannot write %s: %s" % (path, e.strerror))
        if self.dest is not None:
            self.dest.display_name = name
        log("display name %s" % ("cleared" if name is None else "set"))
        return {"display_name": name}

    def v_stop(self, p, c):
        log("stop requested")
        return {"stopping": True}
