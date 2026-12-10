"""The lock of a staged web build: one UAT command or web tool works on a stage at a time.

UAT's steps that work on a stage (stage, package, -archive, -deploy, and the run step while it packages the stage it
serves: WasmPlatform.Automation.cs HoldFolderLock; a command with -archive also holds the lock of the folder it copies
the stage into, from its first step) and the web tools that change one (prewarm_pack.py install, which make runs, and
update_stage_binaries.py) hold <stage folder>.lock, beside the folder, from before they read the stage until after their
last write. A second one waits up to WAIT_S for the lock, then is refused (the tools exit 3). The operating system
releases a lock when its process ends, however it ends. Windows: a lock on byte OFFSET of the file (LockFile, which UAT
calls through FileStream.Lock) through a handle opened to read, so any program can read or copy the file meanwhile;
Linux and macOS: flock(LOCK_EX) of the file (in UAT, the FileShare.None that .NET takes as flock). The lock file is only
opened (made if missing, never truncated), locked and closed, never read or written; a refusal names it, and the
operating system's own tools name the process that holds it.

The model and its stated limits: the lock keeps cooperating UAT steps and web tools apart; a process that puts a link, a
device or another file at a lock path is out of its scope. Only a holder refuses: where no lock can be had (a folder at
the root of a drive or share, a lock file that cannot be made or opened, a file system that cannot lock), the tools say
so and go on without it. On the Linux SMB client a held flock fails with EACCES, which a security policy also gives for
a lock it denies; both sides take it, as .NET does, for a file system that cannot lock, so there the lock keeps no one
out. A Cygwin or MSYS2 Python on Windows, or a Linux Python under WSL on a Windows drive, takes a flock that UAT does
not see. The lock goes by the folder's path as given, its Windows 8.3 short names expanded as UAT's .NET expands them: a
link to a stage folder and the folder it leads to have locks of their own. Not covered: the commands that only read a
stage outside UAT (prewarm_pack.py pack and stamp, check_stage.py, deploy.py run by hand, webrun.py, serve.py), the ones
that write files of their own into one (webrun.py stamp's build-stamp.json, webrun.py stage-program's test program
folders, ias_local_store.py's objects), and the stage -WasmAddTextureSet names, which UAT only reads, take no lock.
"""
import os
import sys
import time
from contextlib import contextmanager
from pathlib import Path

if os.name == "nt":
    import ctypes
    import msvcrt
    from ctypes import wintypes

    _kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    for _call in (_kernel32.LockFile, _kernel32.UnlockFile):
        _call.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.DWORD, wintypes.DWORD, wintypes.DWORD]
        _call.restype = wintypes.BOOL
    _kernel32.GetLongPathNameW.argtypes = [wintypes.LPCWSTR, wintypes.LPWSTR, wintypes.DWORD]
    _kernel32.GetLongPathNameW.restype = wintypes.DWORD
else:
    import fcntl

OFFSET = 1 << 30   # the byte a holder locks on Windows, far past the end of any file at that path, so that the lock (which
                   # Windows enforces on reads) never keeps a program from reading such a file (WasmPlatform.Automation.cs StageLockByte)
ERROR_LOCK_VIOLATION = 33   # Windows: LockFile on a byte another process holds (WasmPlatform.Automation.cs ErrorLockViolation)
WAIT_S, WAIT_STEP_S = 3.0, 0.1   # how long a tool waits for a lock another process holds before it is refused, and how often it
                                 # tries: Windows may let a process that just ended keep its locks a moment longer (LockFileEx),
                                 # so only a holder that is still there refuses (WasmPlatform.Automation.cs StageLockWaitMs)
_held = {}   # the locks this process holds, by lock file: holding one again is a no-op


class StageLockError(Exception):
    """The stage's lock cannot be taken (the tools exit 3)"""


class StageBusy(StageLockError):
    """Another process holds the stage's lock"""


def stage_path(stage) -> str:
    """A stage folder's path as UAT names it: absolute, its Windows 8.3 short names expanded (_long_path). A tool takes it
    once, at its start, and works on the stage by it: a short name of a folder that a restage has removed for a moment can
    no longer be expanded, and would name another lock file than UAT's"""
    return _long_path(os.path.abspath(stage))


def lock_path(stage):
    """The lock file of a stage folder: <folder>.lock beside it, by its path as given (os.path.abspath, its Windows 8.3
    short names expanded: _long_path), as UAT's LockFileOf names it; None for the root of a drive or share, which has no
    folder beside it"""
    folder = _long_path(os.path.abspath(stage))
    return None if os.path.dirname(folder) == folder else Path(folder + ".lock")


def _long_path(folder: str) -> str:
    """Windows: an absolute path with its 8.3 short names expanded, as .NET's Path.GetFullPath expands them for UAT's
    DirectoryReference: the longest part of it that exists through GetLongPathNameW, then the rest as given. Elsewhere, or
    with no '~' in it, the path as it is"""
    if os.name != "nt" or "~" not in folder:
        return folder
    head, rest = folder, ""
    while True:
        buffer = ctypes.create_unicode_buffer(32768)
        size = _kernel32.GetLongPathNameW(head, buffer, len(buffer))
        if 0 < size < len(buffer):
            return buffer.value + rest
        parent = os.path.dirname(head)
        if parent == head:
            return folder
        head, rest = parent, head[len(parent):] + rest


def _lock(fd: int):
    """Locks an open lock file without waiting, as UAT does (WasmPlatform.Automation.cs HoldFolderLock): Windows LockFile on
    byte OFFSET, the call .NET's FileStream.Lock makes; Linux and macOS flock(LOCK_EX). Raises OSError"""
    if os.name == "nt":
        if not _kernel32.LockFile(msvcrt.get_osfhandle(fd), OFFSET & 0xFFFFFFFF, OFFSET >> 32, 1, 0):
            raise ctypes.WinError(ctypes.get_last_error())
    else:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)


def _unlock(fd: int):
    """Lets an open lock file's lock go (closing the file lets it go too)"""
    if os.name == "nt":
        _kernel32.UnlockFile(msvcrt.get_osfhandle(fd), OFFSET & 0xFFFFFFFF, OFFSET >> 32, 1, 0)


def _lock_waiting(fd: int):
    """_lock, tried again every WAIT_STEP_S for up to WAIT_S while another process holds the lock, as UAT waits for it
    (HoldFolderLock). Raises OSError"""
    wait_end = time.monotonic() + WAIT_S
    while True:
        try:
            return _lock(fd)
        except OSError as error:
            if not _is_held(error) or time.monotonic() >= wait_end:
                raise
        time.sleep(WAIT_STEP_S)


def _is_held(error: OSError) -> bool:
    """Whether a lock that failed is held by another process, as UAT sorts it (IsLockConflict): Windows ERROR_LOCK_VIOLATION,
    Linux and macOS EWOULDBLOCK. Any other failure is a file system that cannot lock, EACCES among them: flock gives it for
    a lock a security policy denies, and the Linux SMB client for a lock another process holds, two causes the error cannot
    tell apart (.NET sorts it as no lock to be had too)"""
    return getattr(error, "winerror", None) == ERROR_LOCK_VIOLATION if os.name == "nt" else isinstance(error, BlockingIOError)


@contextmanager
def hold(stage):
    """Holds the stage folder's lock for the with block. Raises StageBusy, naming the lock file, while another process holds
    it (after _lock_waiting); where no lock can be had (any other lock failure: _is_held), it says so and goes on without one. The caller checks
    that the folder is a stage first (or has a lock file), so no lock file is made beside a folder that is no stage"""
    path = lock_path(stage)
    if path is None:
        print(f"stage_lock: {os.path.abspath(stage)} is the root of its drive or share, with no folder beside it for a lock "
              "file; going on without the lock", file=sys.stderr)
        yield
        return
    key = os.path.normcase(str(path))
    if key in _held:
        yield
        return
    if path.is_dir():
        # no lock can be held through a folder, and UAT holds none there (UAT's deployment context makes one for an
        # -archive folder at that path): refused until it is removed, as UAT refuses it
        raise StageLockError(f"{path}, the lock file of {os.path.abspath(stage)}, is a folder (an -archivedirectory named "
                             "it?): remove it, then run this again")
    fd, cannot_lock = None, None
    flags = getattr(os, "O_BINARY", 0)
    # Windows: opened to read, which LockFile needs and which lets any program read or copy the file while it is held (as
    # UAT opens it); Linux and macOS: to write, which an exclusive flock emulated with fcntl locks (NFS) needs
    access = os.O_RDONLY if os.name == "nt" else os.O_RDWR
    try:
        fd = os.open(path, access | os.O_CREAT | flags, 0o666)   # never truncated: the lock file is not written
    except OSError as error:
        # Linux and macOS: a lock file this process cannot open to write, opened to read, takes the lock all the same (where
        # flock is emulated with fcntl locks, NFS, it cannot, and the tool says so below and goes on without the lock); on
        # Windows the first open is already one to read
        try:
            fd = os.open(path, os.O_RDONLY | flags)
        except OSError:
            cannot_lock = f"cannot make or open it: {error.strerror}"
    if fd is None:
        print(f"stage_lock: {path}: {cannot_lock}; going on without the lock", file=sys.stderr)
        yield
        return
    try:
        _lock_waiting(fd)
    except OSError as error:
        if _is_held(error):
            os.close(fd)
            raise StageBusy(f"another UAT command or web tool is working on {os.path.abspath(stage)}: {path} is held; wait "
                            "for it to end, then run this again") from None
        cannot_lock = error.strerror
    except BaseException:
        os.close(fd)
        raise
    if cannot_lock is not None:
        os.close(fd)
        print(f"stage_lock: {path} cannot be locked on this file system ({cannot_lock}); going on without the lock",
              file=sys.stderr)
        yield
        return
    _held[key] = fd
    try:
        yield
    finally:
        del _held[key]
        try:
            _unlock(fd)
        finally:
            os.close(fd)   # which lets the lock go too
