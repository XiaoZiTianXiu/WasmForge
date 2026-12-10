"""Crash and ensure triage for agents.

  python ue_crash_triage.py <crash folder | Saved/Crashes folder | project or program folder> [--json] [--frames 8]
  python ue_crash_triage.py --log <file.log> [--json]          ensures and fatal errors from a log alone

Reads the crash folders the engine writes (`Saved/Crashes/<id>/CrashContext.runtime-xml` and the log copy beside it) and prints
one line per distinct problem: type (Crash, Assert, Ensure, Stall, GPUCrash), count, the error message, and the first frames of
the callstack (`Module!Function [file:line]`), grouped by a signature of the top frames so a hundred copies of one ensure are one
line. Frames come from the XML's CallStack, or from the `[Callstack]` lines of the log (symbolized by the engine at crash time).
Without PDBs the frames are addresses: build with debug info, or read the minidump (`UEMinidump.dmp`) in a debugger.
Exit 0 nothing found, 1 problems found, 2 usage. Standard library only.
"""
import argparse, glob, hashlib, json, os, re, sys
import xml.etree.ElementTree as ET

FRAME_RE = re.compile(r"\[Callstack\]\s+(0x[0-9a-fA-F]+)\s+(\S+?)!(.+?)(?:\s+\[(.+?)\])?\s*$")
LOG_ENSURE_RE = re.compile(r"(Ensure condition failed: .*|Assertion failed: .*|Fatal error: .*)")


def frames_from_log(lines, start=0, limit=40):
    out = []
    for line in lines[start:start + 400]:
        m = FRAME_RE.search(line)
        if m:
            module, func, where = m.group(2), m.group(3).strip(), m.group(4) or ""
            where = re.sub(r"^.*[\\/](Engine|Source|Plugins)[\\/]", r"\1/", where.replace("\\", "/"))
            out.append(f"{module}!{func}" + (f" [{where}]" if where else ""))
            if len(out) >= limit:
                break
        elif out:
            break
    return out


def boring(frame):
    return any(s in frame for s in ("FDebug::", "FWindowsPlatformStackWalk", "FGenericPlatformStackWalk", "ReportEnsure", "CheckVerifyFailed",
                                    "AssertFailed", "LowLevelFatalError", "FOutputDevice", "Ensure", "UE::Logging::Private", "FWindowsErrorOutputDevice",
                                    "!ReportCrash", "!ReportAssert", "OptionallyLogFormattedEnsure", "DispatchCheckVerify"))


def signature(kind, message, frames):
    key_frames = [f.split(" [")[0] for f in frames if not boring(f)][:5]
    msg = re.sub(r"0x[0-9a-fA-F]+|\d+", "#", message)[:160]
    return hashlib.sha1((kind + "|" + msg + "|" + "|".join(key_frames)).encode()).hexdigest()[:12]


def read_crash_dir(d, nframes):
    xml_path = os.path.join(d, "CrashContext.runtime-xml")
    rec = {"folder": d, "type": "Crash", "message": "", "frames": [], "exe": "", "build": ""}
    if os.path.exists(xml_path):
        try:
            root = ET.parse(xml_path).getroot()
            props = root.find("RuntimeProperties")
            get = (lambda k: (props.findtext(k) or "").strip()) if props is not None else (lambda k: "")
            rec["type"] = get("CrashType") or rec["type"]
            rec["message"] = get("ErrorMessage")
            rec["exe"] = get("ExecutableName")
            rec["build"] = get("BuildVersion") + " " + get("BuildConfiguration")
            cs = get("CallStack")
            if cs:
                rec["frames"] = [l.strip() for l in cs.splitlines() if l.strip()][:nframes]
        except ET.ParseError:
            pass
    logs = [p for p in glob.glob(os.path.join(d, "*.log"))]
    if logs and not rec["frames"]:
        lines = open(logs[0], encoding="utf-8", errors="replace").read().splitlines()
        anchor = 0
        for i, line in enumerate(lines):
            if rec["message"] and rec["message"][:40] in line or LOG_ENSURE_RE.search(line):
                anchor = i
                if not rec["message"]:
                    rec["message"] = LOG_ENSURE_RE.search(line).group(1).strip()
        rec["frames"] = frames_from_log(lines, anchor)[:nframes]
    return rec


def from_log(path, nframes):
    lines = open(path, encoding="utf-8", errors="replace").read().splitlines()
    out = []
    for i, line in enumerate(lines):
        m = LOG_ENSURE_RE.search(line)
        if m:
            kind = "Ensure" if "Ensure" in m.group(1) else ("Assert" if "Assertion" in m.group(1) else "Crash")
            out.append({"folder": path, "type": kind, "message": m.group(1).strip(), "frames": frames_from_log(lines, i)[:nframes], "exe": "", "build": ""})
    return out


def collect(target, nframes):
    if os.path.exists(os.path.join(target, "CrashContext.runtime-xml")):
        return [read_crash_dir(target, nframes)]
    dirs = []
    for pattern in ("*/CrashContext.runtime-xml", "Saved/Crashes/*/CrashContext.runtime-xml", "**/Saved/Crashes/*/CrashContext.runtime-xml"):
        dirs += [os.path.dirname(p) for p in glob.glob(os.path.join(target, pattern), recursive=True)]
    return [read_crash_dir(d, nframes) for d in sorted(set(dirs))]


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("target", nargs="?")
    ap.add_argument("--log")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--frames", type=int, default=8)
    a = ap.parse_args(argv)
    if not a.target and not a.log:
        ap.print_usage()
        return 2
    recs = from_log(a.log, a.frames) if a.log else collect(a.target, a.frames)
    for r in recs:  # the message only: the XML appends "Stack:" and the raw frames
        r["message"] = " ".join(l.strip() for l in r["message"].split("Stack:")[0].splitlines() if l.strip())
    groups = {}
    for r in recs:
        sig = signature(r["type"], r["message"], r["frames"])
        g = groups.setdefault(sig, {"signature": sig, "type": r["type"], "count": 0, "message": r["message"], "frames": r["frames"], "examples": []})
        g["count"] += 1
        if len(g["examples"]) < 3:
            g["examples"].append(r["folder"])
    out = sorted(groups.values(), key=lambda g: -g["count"])
    if a.json:
        print(json.dumps(out, indent=1))
    else:
        if not out:
            print("no crashes, asserts or ensures found")
        for g in out:
            print(f"{g['count']:4d} x {g['type']:<7} {g['signature']}  {g['message'][:200]}")
            for f in [f for f in g["frames"] if not boring(f)][:a.frames]:
                print(f"            {f}")
            print(f"            e.g. {g['examples'][0]}")
    return 1 if out else 0


if __name__ == "__main__":
    sys.exit(main())
