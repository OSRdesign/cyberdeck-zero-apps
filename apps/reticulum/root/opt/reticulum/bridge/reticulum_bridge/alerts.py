# SPDX-License-Identifier: MIT
"""New-message alerts: a toast and a beep, asked of the launcher through launcher.sock (docs/APP-CONTRACT.md section 14).

This is the only place that talks to the launcher. The requests used are `toast <text>` and `beep notify` (one request
line, one reply line, at most 254 bytes plus the newline, one connection per request; the launcher shows the toast when
it is in front, the beep plays at the volume in force). The socket is `$XDG_RUNTIME_DIR/applaunch/launcher.sock`
(no /tmp fallback; `RETICULUM_BRIDGE_LAUNCHER_SOCK` replaces the path: used by the tests).

The beep is a sound option (contract sections 5c and 14): it is asked only when the launcher's `board.state` says
`sound=1` and its `requests` list `beep`. The file is read before each alert (the sound output can change while the
launcher runs); a missing file, a launcher that is gone or a missing key means no beep.

No socket, no reply in time or `err ...`: the alert is dropped silently (an older launcher or none: contract section 7),
and the failure is remembered for 10 s so a burst does not retry per message. A request waits 0.2 s at most. At most one
alert per 2 s. The message text never goes into a request: the toast names the sender only. Requests run on a
short-lived thread of their own, never on an RNS or request thread.
"""
import os
import socket
import threading
import time

MIN_GAP = 2.0
FAIL_BACKOFF = 10.0
TIMEOUT = 0.2
MAX_LINE = 254
MAX_STATE = 1535


def socket_path():
    p = os.environ.get("RETICULUM_BRIDGE_LAUNCHER_SOCK")
    if p:
        return p
    run = os.environ.get("XDG_RUNTIME_DIR")
    return os.path.join(run, "applaunch", "launcher.sock") if run else None


def board_path():
    """Where the launcher writes board.state (the order of the toolkit's cp0_app_state_path)."""
    d = os.environ.get("APPLAUNCH_STATE_DIR")
    if d:
        return os.path.join(d, "board.state")
    run = os.environ.get("XDG_RUNTIME_DIR")
    return os.path.join(run, "applaunch", "board.state") if run else "/tmp/applaunch-board.state"


def _alive(pid):
    try:
        os.kill(pid, 0)
    except PermissionError:
        return True                                      # alive, another user's
    except (OSError, OverflowError):
        return False
    return True


def beep_offered(path=None):
    """True when board.state is a live launcher's, says sound=1 and lists the `beep` request."""
    try:
        with open(path or board_path(), "rb") as f:
            text = f.read(MAX_STATE).decode("utf-8", "replace")
    except OSError:
        return False
    keys = dict(line.split("=", 1) for line in text.split("\n") if "=" in line)
    try:
        version, pid = int(keys.get("v", "")), int(keys.get("pid", ""))
    except ValueError:
        return False
    if version != 1 or pid <= 0 or not _alive(pid):
        return False
    return keys.get("sound") == "1" and "beep" in keys.get("requests", "").split(",")


def clean(text, limit=60):
    """Printable, one line, short: it ends up on the launcher's toast."""
    text = "".join(ch if ch.isprintable() else " " for ch in text).strip()
    return text if len(text) <= limit else text[:limit - 1] + "…"


def request(line, path=None, timeout=TIMEOUT):
    """One request to the launcher, `timeout` seconds in all. Returns the reply line, or None when there is no service."""
    path = path or socket_path()
    data = line.encode("utf-8")
    if not path or len(data) > MAX_LINE:
        return None
    end = time.monotonic() + timeout
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)

    def left():
        s.settimeout(max(0.001, end - time.monotonic()))

    try:
        left()
        s.connect(path)
        left()
        s.sendall(data + b"\n")
        buf = b""
        while b"\n" not in buf and len(buf) < 512:
            left()
            chunk = s.recv(512)
            if not chunk:
                break
            buf += chunk
        return buf.split(b"\n", 1)[0].decode("utf-8", "replace") or None
    except OSError:
        return None
    finally:
        s.close()


def _ok(reply):
    return reply is not None and (reply == "ok" or reply.startswith("ok "))


class Alerter:
    """alert(sender_name) -> True when the alert was handed to a worker thread."""

    def __init__(self, log=lambda m: None, path=None, board=None):
        self.log, self.path, self.board = log, path, board
        self.lock = threading.Lock()
        self.last = 0.0
        self.down_until = 0.0
        self.sent = 0                                       # alerts handed on (for the tests)

    def alert(self, sender):
        now = time.monotonic()
        with self.lock:
            if now < self.down_until or now - self.last < MIN_GAP:
                return False
            self.last = now
            self.sent += 1
        threading.Thread(target=self._run, args=(sender,), name="alert", daemon=True).start()
        return True

    def _failed(self, what, reply):
        with self.lock:
            self.down_until = time.monotonic() + FAIL_BACKOFF
        self.log("alert: %s: %s (alerts are dropped for %d s)" % (
            what, "the launcher did not answer" if reply is None else "refused (%s)" % clean(reply, 20), FAIL_BACKOFF))

    def _run(self, sender):
        who = clean(sender) if sender else "someone"
        reply = request("toast New message from " + who, self.path)
        if not _ok(reply):
            self._failed("toast", reply)
            return
        if not beep_offered(self.board):
            return
        reply = request("beep notify", self.path)
        if not _ok(reply):
            self._failed("beep", reply)
