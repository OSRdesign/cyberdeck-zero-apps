# SPDX-License-Identifier: MIT
"""Whether a connection can come up, asked before RNS is asked (0.3.7).

RNS ends the whole process when it cannot create an interface (a port in use, an address that is not this machine's, a
program that is not there). For what can be known beforehand the bridge looks first and refuses the request: the ports a
connection listens on are bound for a moment and let go again, with the socket options RNS 1.6.1 uses, and the program of
a pipe is searched. Nothing is sent. What cannot be known here is covered by Bridge._mark (the next start leaves such a
connection off).
"""
import errno
import fcntl
import shlex
import shutil
import socket
import struct
import time

from . import BridgeError

PORT_WAIT = 3.0                     # a port that is still being let go gets this long
SIOCGIFADDR, SIOCGIFBRDADDR = 0x8915, 0x8919


def _set(sec, *keys):
    for k in keys:
        v = sec.get(k)
        if v not in (None, ""):
            return v
    return None


def in_use_error(port, host):
    return BridgeError("busy", "Port %d on %s is already in use. Choose another port." % (port, host), port=str(port))


def _port(value):
    try:
        port = int(value)
    except (TypeError, ValueError):
        port = 0
    if not 0 < port < 65536:
        raise BridgeError("port_error", "%s is not a port number. Enter a number from 1 to 65535." % (value,))
    return port


def _yes(v):
    return str(v).strip().lower() in ("yes", "true", "on", "1")


def _ioctl_ipv4(device, request):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        raw = fcntl.ioctl(s.fileno(), request, struct.pack("256s", device.encode()[:15]))
        return socket.inet_ntoa(raw[20:24])
    except OSError:
        return None
    finally:
        s.close()


def _ipv6_of(device):
    try:
        with open("/proc/net/if_inet6") as f:
            rows = [line.split() for line in f]
    except OSError:
        return None
    for row in rows:
        if len(row) >= 6 and row[5] == device:
            raw = bytes.fromhex(row[0])
            scope = int(row[1], 16) if raw[:2] == b"\xfe\x80" else 0
            return socket.AF_INET6, (socket.inet_ntop(socket.AF_INET6, raw), 0, 0, scope)
    return None


def _device_address(device, port, prefer_ipv6):
    v4 = _ioctl_ipv4(device, SIOCGIFADDR)
    v6 = _ipv6_of(device)
    if v6 and (prefer_ipv6 or not v4):
        return v6[0], (v6[1][0], port) + v6[1][2:]
    if v4:
        return socket.AF_INET, (v4, port)
    raise BridgeError("port_error", "No network device named %s has an address. Check the name and the network." % device)


def _host_address(host, port, kind, prefer_ipv6=False, only_ipv4=False):
    try:
        found = socket.getaddrinfo(host, port, socket.AF_INET if only_ipv4 else 0, kind)
    except (OSError, UnicodeError):
        raise BridgeError("port_error", "%s is not an address this deck can listen on. Change Listen at." % host)
    want = socket.AF_INET6 if prefer_ipv6 else socket.AF_INET
    best = next((i for i in found if i[0] == want), found[0])
    return best[0], best[4]


def listeners(sec):
    """[(family, socket type, address, reuse)] of the ports RNS will bind for this section."""
    t = sec.get("type")
    prefer = _yes(sec.get("prefer_ipv6", "no"))
    device = _set(sec, "device")
    if t == "TCPServerInterface" or (t == "BackboneInterface" and not _set(sec, "remote", "target_host")):
        port = _set(sec, "port", "listen_port")
        host = _set(sec, "listen_on", "listen_ip") if t == "BackboneInterface" else _set(sec, "listen_ip")
        if port is None or (host is None and device is None):
            return []                                       # refused as incomplete (options.missing_required)
        port = _port(port)
        family, address = (_device_address(device, port, prefer) if device is not None
                           else _host_address(host, port, socket.SOCK_STREAM, prefer))
        return [(family, socket.SOCK_STREAM, address, True)]
    if t == "UDPInterface":
        host, port = _set(sec, "listen_ip"), _set(sec, "listen_port", "port")
        if device is not None and (host is None or _set(sec, "forward_ip") is None):
            broadcast = _ioctl_ipv4(device, SIOCGIFBRDADDR)
            if broadcast in (None, "0.0.0.0"):
                raise BridgeError("port_error", "The network device %s cannot broadcast. Choose another device." % device)
            host = host if host is not None else broadcast
        if host is None or port is None:
            return []                                       # sends only
        family, address = _host_address(host, _port(port), socket.SOCK_DGRAM, only_ipv4=True)
        return [(family, socket.SOCK_DGRAM, address, False)]
    return []


def _probe(family, kind, address, reuse):
    s = socket.socket(family, kind)
    try:
        if reuse:
            s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind(address)
    finally:
        s.close()


def _clash(a, b):
    wild = ("0.0.0.0", "::")
    return a[0] == b[0] and a[1] == b[1] and (a[2] == b[2] or a[2] in wild or b[2] in wild)


def check(sec, wait=PORT_WAIT, claimed=None):
    """Raises BridgeError when the section cannot come up. `claimed` (a list) collects the ports of the sections checked
    before this one that are not bound yet (at the start of the bridge)."""
    if sec.get("type") == "PipeInterface" and _set(sec, "command"):
        try:
            argv = shlex.split(str(sec["command"]))
        except ValueError:
            argv = []
        if not argv or not shutil.which(argv[0]):
            raise BridgeError("not_found", "The program %s was not found. Install it or change Program." % (
                argv[0] if argv else sec["command"]))
    mine = []
    for family, kind, address, reuse in listeners(sec):
        host, port = address[0], address[1]
        busy = in_use_error(port, host)
        if claimed is not None:
            if any(_clash((kind, port, host), c) for c in claimed):
                raise busy
            mine.append((kind, port, host))
        end = time.monotonic() + wait
        while True:
            try:
                _probe(family, kind, address, reuse)
                break
            except OSError as e:
                if e.errno == errno.EADDRINUSE:
                    if time.monotonic() < end:
                        time.sleep(0.2)
                        continue
                    raise busy
                if e.errno in (errno.EACCES, errno.EPERM):
                    raise BridgeError("permission", "Port %d needs administrator rights: choose one above 1023." % port)
                if e.errno == errno.EADDRNOTAVAIL:
                    raise BridgeError("port_error", "%s is not an address of this deck. Change Listen at." % host)
                raise BridgeError("port_error", "Port %d on %s cannot be used (%s). Choose another port." % (port, host,
                                                                              e.strerror))
    if claimed is not None:
        claimed.extend(mine)
