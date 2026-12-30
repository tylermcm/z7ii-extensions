"""FIFO access to one Z 7II across processes and working trees."""

from contextlib import contextmanager
import errno
import json
import os
from pathlib import Path
import sys
import threading
import time

if os.name == 'nt':
    import msvcrt
    ROOT = Path(os.environ['LOCALAPPDATA']) / 'Z72' / 'usb'
else:
    import fcntl
    ROOT = Path(os.environ.get('XDG_STATE_HOME', Path.home() / '.local/state')) / 'Z72' / 'usb'


_local = threading.local()


def _lock(file):
    try:
        if os.name == 'nt':
            file.seek(0)
            msvcrt.locking(file.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            fcntl.flock(file, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError as error:
        if error.errno not in (errno.EACCES, errno.EAGAIN):
            raise
        return False
    return True


@contextmanager
def _queue():
    # Serialize ticket assignment and snapshots only. Each client keeps its own
    # ticket locked while waiting AND running. Closing it also handles crashes.
    ROOT.mkdir(parents=True, exist_ok=True)
    with (ROOT / 'queue.lock').open('a+b') as gate:
        deadline = time.monotonic() + 5
        while not _lock(gate):
            if time.monotonic() >= deadline:
                raise RuntimeError('USB queue metadata is busy.')
            time.sleep(.01)
        entries = {}
        for path in sorted(p for p in ROOT.iterdir() if p.suffix == '.ticket'):
            with path.open('r+b') as file:
                if not _lock(file):
                    # Byte zero is mandatory-locked on Windows.
                    file.seek(1)
                    entries[path] = json.load(file)
                    continue
            path.unlink()
        yield entries


def _write(file, entry):
    file.seek(1)
    file.write(json.dumps(entry).encode('ascii'))
    file.truncate()
    file.flush()


def _describe(entries):
    now = time.time()
    owner = None
    waiting = []
    for entry in entries.values():
        if 'started' in entry:
            if owner is not None:  # usb-run waits for its foreground child.
                continue
            idle = round(now - entry['activity'], 1)
            owner = dict(entry, held_seconds=round(now - entry['started'], 1),
                         idle_seconds=idle, stalled=idle >= 60)
        else:
            waiting.append(dict(entry, waited_seconds=round(now - entry['queued'], 1)))
    return {'owner': owner, 'waiting': waiting}


def usb_status():
    """Inspect the local queue without opening the camera or joining the line."""
    with _queue() as entries:
        return _describe(entries)


def progress(phase=None):
    """Record real activity only. Limit metadata writes during streaming."""
    if not hasattr(_local, 'ticket'):
        return
    file, entry = _local.ticket
    now = time.time()
    if phase is None and now - entry['activity'] < 1:
        return
    if phase is not None:
        entry['phase'] = phase
    entry['activity'] = now
    with _queue():
        _write(file, entry)


@contextmanager
def usb_operation(task=None, timeout=180):
    """One synchronous camera operation, reentrant on its calling thread."""
    if hasattr(_local, 'ticket'):
        yield
        return
    entry = dict(task=task or Path(sys.argv[0]).name, pid=os.getpid(),
                 thread=os.environ.get('CODEX_THREAD_ID'), queued=time.time())
    deadline = time.monotonic() + timeout
    with _queue() as entries:
        parent = os.environ.get('Z72_USB_PARENT')
        if parent:
            # Sort immediately before the waiting parent. The child keeps its
            # own OS lock so a killed wrapper cannot expose an active camera.
            first = next(iter(entries), None)
            owner = entries.get(first)
            if (not owner or 'started' not in owner or parent != str(os.getppid())
                    or owner['pid'] != os.getppid()):
                raise RuntimeError('Expected a direct foreground child of the active usb-run.')
            path = first.with_suffix('.child.ticket')
            entry.update(task=owner['task'], started=owner['started'], phase=owner['phase'], activity=time.time())
        else:
            number = 1 + max((int(p.name.split('.')[0]) for p in entries), default=0)
            path = ROOT / f'{number:012d}.ticket'
        file = path.open('x+b')
        try:
            if not _lock(file):
                raise RuntimeError('Could not reserve USB ticket.')
            _write(file, entry)
        except BaseException:
            file.close()
            raise
    try:
        while 'started' not in entry:
            with _queue() as entries:
                if next(iter(entries)) == path:
                    entry.update(started=time.time(), activity=time.time(), phase=entry['task'])
                    _write(file, entry)
                    break
                if time.monotonic() >= deadline:
                    raise RuntimeError(f'USB queue timeout: {_describe(entries)}')
            time.sleep(.15)
        _local.ticket = file, entry
        try:
            yield
        finally:
            del _local.ticket
    finally:
        # The next snapshot reaps this ticket even if cleanup was interrupted.
        file.close()
        with _queue():
            pass
