# SPDX-License-Identifier: MIT
"""A forked process keeps none of the bridge's sockets or serial ports (0.3.7).

RNS makes its proof-of-work stamps in worker processes made with fork (RNS/Stamps.py), which start with a copy of every
open descriptor. A listening socket the bridge then closes stays open in the workers for as long as the stamp takes
(seconds on a PC, minutes on a small board), the next bind of that port fails ([Errno 98]) and RNS ends the process.
The workers only compute and report over pipes, so Python's public fork hooks (os.register_at_fork) take the rest from
them: in the new process every socket and terminal device above stderr, and the lock file of the run folder, is replaced
by /dev/null. Replaced, not closed or shut down: the descriptor number stays taken, and the parent's socket is not
touched. fork() returns in the parent only once the new process has done that.

GATE: whoever takes a connection down and up again holds it, so that no process is forked in between.
"""
import os
import select
import stat
import threading

GATE = threading.RLock()
GATE_WAIT = 30.0                    # a fork never waits longer for a connection that is being changed
CHILD_WAIT = 10.0                   # nor longer for the new process to let go
_forks = {}                         # thread id -> (gate held, read end, write end) of the fork it is making
_installed = False


def install():
    """Registers the hooks, once per process; before RNS is imported, so that every fork it makes is covered."""
    global _installed
    if not _installed:
        os.register_at_fork(before=_before, after_in_parent=_after_in_parent, after_in_child=_after_in_child)
        _installed = True


def release_inherited(keep=()):
    """In a new process only: see above."""
    null = os.open(os.devnull, os.O_RDWR)
    try:
        for entry in os.listdir("/proc/self/fd"):
            fd = int(entry)
            if fd <= 2 or fd == null or fd in keep:
                continue
            try:
                mode = os.fstat(fd).st_mode
                drop = (stat.S_ISSOCK(mode) or (stat.S_ISCHR(mode) and os.isatty(fd))
                        or (stat.S_ISREG(mode) and os.readlink("/proc/self/fd/%d" % fd).endswith("/bridge.lock")))
                if drop:
                    os.dup2(null, fd, inheritable=False)
            except OSError:
                pass                                    # the descriptor of the listing itself, already closed
    finally:
        os.close(null)


def _before():
    held = GATE.acquire(timeout=GATE_WAIT)
    r, w = os.pipe()
    _forks[threading.get_ident()] = (held, r, w)


def _after_in_parent():
    entry = _forks.pop(threading.get_ident(), None)
    if entry is None:
        return
    held, r, w = entry
    try:
        os.close(w)
        select.select([r], [], [], CHILD_WAIT)          # end of file: the new process closed its end (or fork failed)
    finally:
        os.close(r)
        if held:
            GATE.release()


def _after_in_child():
    entry = _forks.pop(threading.get_ident(), None)
    if entry is None:
        return
    _, r, w = entry
    try:
        release_inherited()
    finally:
        os.close(r)
        os.close(w)
