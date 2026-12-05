"""Checks of the Windows installer / uninstaller scripts (packaging/windows), run on copies that install into a
folder of the test's own: nothing is written to Program Files and nothing asks for administrator rights.

usage: python tests/check_install_bat.py [--no-delete] [--work <new folder>] [<folder with the two .bat files>]
exit code 0 = every check passes

The copies differ from the real scripts in three lines only: the destination (a folder under the work folder),
the "am I administrator" test (replaced by a command with a fixed answer; left as it is when this already runs
as administrator), and the line that restarts the script with administrator rights (replaced by a marker file,
so the test can see whether that line was reached).
--no-delete changes a fourth line, for machines where the test may not delete anything: the scripts' rmdir of
the installed folder becomes a move into <work>/removed. Windows refuses that move while a file in the folder
is held open, as it refuses to delete that file, so the checks come out the same.
The work folder (by default a new temporary folder) is left in place.
"""
import argparse
import ctypes
import itertools
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ap = argparse.ArgumentParser()
ap.add_argument("folder", nargs="?", default=os.path.join(HERE, "..", "packaging", "windows"))
ap.add_argument("--work", help="a folder that does not exist yet (default: a new temporary folder)")
ap.add_argument("--no-delete", action="store_true", help="the scripts' rmdir becomes a move into <work>/removed")
args = ap.parse_args()
SRC = os.path.abspath(args.folder)
if args.work:
    WORK = os.path.abspath(args.work)
    os.makedirs(WORK)
else:
    WORK = tempfile.mkdtemp(prefix="kanna_bat_")
REMOVED = os.path.join(WORK, "removed")
os.makedirs(REMOVED)
fails = 0


def check(what, ok, detail=""):
    global fails
    fails += 0 if ok else 1
    print(f"[{'OK  ' if ok else 'FAIL'}] {what}" + (f"  ({detail})" if detail else ""), flush=True)


def script(kind):
    """The installer (kind 0) or uninstaller (kind 1) as bytes: told apart by content, the file names are not ASCII."""
    for name in sorted(os.listdir(SRC)):
        if name.lower().endswith(".bat"):
            raw = open(os.path.join(SRC, name), "rb").read()
            if (b"xcopy" in raw) == (kind == 0):
                return raw
    raise RuntimeError("script not found in " + SRC)


IS_ADMIN = subprocess.run("fltmc", shell=True, capture_output=True).returncode == 0
numbers = itertools.count(1)


def make(raw, admin, dst=None):
    """A copy of the script next to the test's Kanna.vst3, installing into dst (default: a new folder).
    admin: True / False = the answer its administrator test gets, None = keep the real test."""
    n = next(numbers)
    dst = dst or os.path.join(WORK, f"dst{n}", "Kanna.vst3")
    marker = os.path.join(WORK, f"relaunched{n}.txt")
    out, n_dst, n_admin, n_ps, n_rm = [], 0, 0, 0, 0
    for line in raw.decode("ascii").splitlines():
        indent = line[:len(line) - len(line.lstrip())]
        if line.startswith('set "DST='):
            line, n_dst = f'set "DST={dst}"', n_dst + 1
        elif re.match(r"\s*(net session|fltmc)\b", line):
            n_admin += 1
            if admin is not None:
                line = indent + ("ver >nul" if admin else "cmd /c exit 1")
        elif line.lstrip().startswith("powershell "):
            line, n_ps = indent + f'echo relaunch>>"{marker}" & ver >nul', n_ps + 1
        if args.no_delete and 'rmdir /s /q "%DST%"' in line:
            line, n_rm = line.replace('rmdir /s /q "%DST%"', f'move "%DST%" "{REMOVED}\\r{n}_%RANDOM%%RANDOM%"'), n_rm + 1
        out.append(line)
    assert (n_dst, n_admin, n_ps) == (1, 1, 1) and n_rm == (1 if args.no_delete else 0), (n_dst, n_admin, n_ps, n_rm)
    path = os.path.join(WORK, f"run{n}.bat")
    open(path, "wb").write(("\r\n".join(out) + "\r\n").encode("ascii"))
    return path, dst, marker


def run(path, arg):
    r = subprocess.run(["cmd", "/c", path, arg], capture_output=True, text=True, errors="replace",
                       stdin=subprocess.DEVNULL, timeout=120)
    return r.stdout + r.stderr


def last(out, n=1):
    """The script's own report: its last n lines that start with [OK] / [FAIL] (or anything, if there are none)."""
    lines = [l.strip() for l in out.strip().splitlines() if l.strip()]
    own = [l for l in lines if l.startswith("[")] or lines
    return " / ".join(own[-n:]) if own else "no output"


DLL = os.path.join("Contents", "x86_64-win", "Kanna.vst3")
NEW, OLD = b"new plug-in " * 1000, b"old plug-in " * 700


def put(folder, content):
    """A Kanna.vst3 folder: the plug-in file and the module info, as in the real bundle."""
    os.makedirs(os.path.join(folder, "Contents", "x86_64-win"), exist_ok=True)
    open(os.path.join(folder, DLL), "wb").write(content)
    os.makedirs(os.path.join(folder, "Contents", "Resources"), exist_ok=True)
    open(os.path.join(folder, "Contents", "Resources", "moduleinfo.json"), "w").write("{}")


def plugin_file(folder):
    p = os.path.join(folder, DLL)
    return open(p, "rb").read() if os.path.exists(p) else None


def lock(path):
    """Hold the file the way a host holds a loaded plug-in: others may read it, not write or delete it."""
    k = ctypes.windll.kernel32
    k.CreateFileW.restype = ctypes.c_void_p
    k.CreateFileW.argtypes = [ctypes.c_wchar_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32,
                              ctypes.c_uint32, ctypes.c_void_p]
    h = k.CreateFileW(path, 0x80000000, 0x1, None, 3, 0, None)   # GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING
    assert h not in (None, ctypes.c_void_p(-1).value), "could not hold " + path
    return h


def unlock(h):
    ctypes.windll.kernel32.CloseHandle(ctypes.c_void_p(h))


INSTALL, UNINSTALL = script(0), script(1)
put(os.path.join(WORK, "Kanna.vst3"), NEW)
admin = None if IS_ADMIN else True
print("scripts: " + SRC)
print("work folder (left in place): " + WORK + ("  [--no-delete: rmdir runs as a move into 'removed']" if args.no_delete else ""))
print("running as administrator: " + ("yes (the real administrator test is used)" if IS_ADMIN else "no (the test is answered 'yes')"))

check("both scripts have Windows line endings only", all(b"\n" not in raw.replace(b"\r\n", b"") for raw in (INSTALL, UNINSTALL)))

# ---------------------------------------------------------------- installer
bat, dst, _ = make(INSTALL, admin)
out = run(bat, "/nopause")
check("install into an empty folder: [OK] and the new file is in place", "[OK] Installed" in out and plugin_file(dst) == NEW, last(out, 2))

# an older version is installed and a host has it loaded
put(dst, OLD)
h = lock(os.path.join(dst, DLL))
out = run(bat, "/nopause")
unlock(h)
check("plug-in in use (file held open): the old file is still there ...", plugin_file(dst) == OLD)
check("... and the installer says so instead of [OK]", "[OK]" not in out and "[FAIL]" in out and "in use" in out, last(out, 2))
out = run(bat, "/nopause")
check("after the host is closed the same installer replaces it", "[OK] Installed" in out and plugin_file(dst) == NEW, last(out, 2))

# the copy started with administrator rights ("/elevated") must never ask for them again, also where the
# administrator test cannot succeed
bat, dst, marker = make(INSTALL, False)
out = run(bat, "/elevated")
check("installer /elevated with a failing administrator test: no second request", not os.path.exists(marker))
check("  ... and it did the copying", plugin_file(dst) == NEW)

# without rights: one request (the copy itself is the elevated script's), then the check of the result
bat, dst, marker = make(INSTALL, False)
put(dst, NEW)
out = run(bat, "/nopause")
check("installer without rights: asks once, then checks what is installed",
      os.path.exists(marker) and open(marker).read().count("relaunch") == 1 and "[OK] Installed" in out, last(out, 2))
bat, dst, marker = make(INSTALL, False)
put(dst, OLD)
out = run(bat, "/nopause")
check("  ... and reports an old file left in place (the elevated copy could not replace it)",
      "[OK]" not in out and "[FAIL]" in out and "in use" in out, last(out, 2))

# ---------------------------------------------------------------- uninstaller
ubat, dst, marker = make(UNINSTALL, False)
put(dst, NEW)
out = run(ubat, "/elevated")
check("uninstaller /elevated with a failing administrator test: no second request", not os.path.exists(marker))
check("  ... and it removed the plug-in", not os.path.exists(dst))

ubat, dst, _ = make(UNINSTALL, admin)
out = run(ubat, "/nopause")
check("uninstaller with nothing installed says so", "Not installed" in out, last(out))

ubat, dst, _ = make(UNINSTALL, admin)
put(dst, NEW)
h = lock(os.path.join(dst, DLL))
out = run(ubat, "/nopause")
unlock(h)
check("uninstall while the plug-in is in use: reported as not removed, with what to do",
      "[FAIL]" in out and "[OK]" not in out and "run this again" in out and os.path.exists(os.path.join(dst, DLL)), last(out, 2))
out = run(ubat, "/nopause")
check("uninstall: [OK] and the folder is gone", "[OK] Removed" in out and not os.path.exists(dst), last(out))

print("ALL OK" if fails == 0 else f"{fails} FAILED")
sys.exit(1 if fails else 0)
