"""Digest of an Unreal Engine log for agents: what went wrong, in a few lines instead of 100,000.

  python ue_log_digest.py <log> [--baseline <older log>] [--top 20] [--json]
  python ue_log_digest.py --self-test

Reads a text log (`[2026.10.31-08.00.00:123][  0]LogCategory: Error: message`, with or without the time prefix), a JSON-lines
log or stdout (-JsonStdOut / agent mode: one {"time", "category", "verbosity", "message", ...} object per line), and the C#
tools' JSON events ({"level": ..., "message": ...}), plus the lines compilers, the header tool and linkers print into
UnrealBuildTool's Log.txt (`<file>(<line>[,<col>]): [fatal ]error|Error|warning: ...`, `<file>:<line>:<col>: error: ...`,
`lld-link: error: ...`, `LINK : fatal error LNK1181: ...`, `clang++: error: ...`, `undefined reference to ...`). Prints:
  - distinct errors and warnings, grouped by category and by message with numbers, paths and hex ids folded, each with its
    count and first line number (and the source location when the record carries one);
  - a flood report: the categories with the most lines (one category often hides the real error: a trace category was 69,862
    of 72,283 lines in one large-game web port run);
  - a Python traceback as one error: its exception line, with the last frame (the line to look at);
  - UE_RUN markers and the exit lines (`Engine exit requested (reason: ...)`, a commandlet's result, UBT's and UAT's result),
    when present.
With --baseline, problems that also occur in the baseline log are left out (only new ones are shown).
Exit code: 0 no errors, 1 errors found, 2 usage error. Standard library only.
"""
from __future__ import annotations

import argparse
import collections
import json
import re
import sys
from pathlib import Path

# the message keeps its indentation (one space after the colon is the separator): a Python traceback needs it
TEXT_LINE = re.compile(r"^(?:\[[^\]]*\]\[\s*\d+\])?\s*(?P<category>Log\w+|\w+):(?:\s*(?P<verbosity>Fatal|Error|Warning|Display|Log|Verbose|VeryVerbose):)?\s?(?P<message>.*)$")
UE_RUN = re.compile(r"\bUE_RUN [A-Z][A-Z0-9_]*\b.*$")
# compiler, header tool and linker lines (UnrealBuildTool's Log.txt and step output carry no log category); the path may hold
# parentheses ("Program Files (x86)"): the location is the last "(<line>[,<col>])" before ": error"
TOOL_LINE = re.compile(r"^(?:\[[^\]]*\]\s*)*\s*(?P<path>(?:[A-Za-z]:)?[^:\r\n]*?[^\s:])\((?P<line>\d+)(?:[,:]\d+)?\)\s*:\s*"
                       r"(?P<severity>fatal error|error|Error|warning|Warning)\b:?\s*(?P<message>.*)$")
# clang and gcc style: <file>:<line>[:<col>]: error: ... (a file name with an extension, or a path with a directory for
# extensionless headers such as .../c++/v1/vector; "LogFoo: Error:" never matches, it has no ":<line>:")
COLON_LINE = re.compile(r"^(?:\[[^\]]*\]\s*)*\s*(?P<path>(?:[A-Za-z]:)?[^:\s][^:\r\n]*?(?:\.\w+|[\\/][^:\\/\s]+)):(?P<line>\d+)(?::\d+)?:\s*"
                        r"(?P<severity>fatal error|error|warning):\s*(?P<message>.*)$")
# a linker or compiler driver by name (any case, with a directory, a version suffix or .exe), or the object file, library or
# binary a linker diagnostic is attributed to (MSVC: "Foo.cpp.obj : error LNK2019")
LINKER_TOOLS = (r"(?i:lld-link|ld(?:64)?\.lld|wasm-ld|ld\.(?:bfd|gold)|ld|link|collect2|clang-cl|clang\+\+|clang|g\+\+|gcc|c\+\+|cc|"
                r"em\+\+|emcc)")
LINKER_LINE = re.compile(r"^(?:\[[^\]]*\]\s*)*\s*(?P<tool>(?:(?:[A-Za-z]:)?[^:\r\n]*[\\/])?" + LINKER_TOOLS + r"(?:-\d+(?:\.\d+)*)?|"
                         r"(?:[A-Za-z]:)?[^\s:()][^:()\r\n]*?\.(?:obj|o|lib|a|dll|exe|so|dylib)(?:\([^()\r\n]*\))?)(?:\.exe)?"
                         r"\s*:\s*(?P<severity>fatal error|error|warning)\b:?\s*(?P<message>.*)$")
# linker failures in other shapes: "error LNK2019: ...", "/usr/bin/ld: Foo.o: in function ...: undefined reference to ...",
# "ld: symbol(s) not found for architecture arm64"
LINK_FAILURE = re.compile(r"\b(?P<severity>(?:fatal )?error|warning) LNK\d+\b|\bundefined reference to\b|\bundefined symbols?\b|"
                          r"\bunresolved external symbol\b|\bmultiple definition of\b|\bmultiply defined\b|\bduplicate symbol\b|"
                          r"\bsymbol\(s\) not found\b|\bcannot find -l\S+|\blinker command failed\b", re.IGNORECASE)
# Apple ld names the missing symbols on the lines after "Undefined symbols for architecture arm64:"
APPLE_UNDEFINED = re.compile(r"^\s*Undefined symbols for architecture \S+:\s*$")
APPLE_SYMBOL = re.compile(r'^\s+"(?P<symbol>[^"]+)", referenced from:')
TRACEBACK = "Traceback (most recent call last):"
PY_FRAME = re.compile(r'^File "[^"]+", line \d+')
# Python's own library (a frame there is not the line to fix): <prefix>/lib/python3.x/, <python home>/[<platform>/]Lib/,
# site-packages, frozen modules; an application folder named lib is not
PY_LIBRARY = re.compile(r"[\\/]lib[\\/]python3[\d.]*[\\/]|[\\/][Pp]ython3?[\d.]*[\\/](?:[^\\/\"]+[\\/])?Lib[\\/]|"
                        r"site-packages|<frozen ")
PY_NAMED_EXCEPTION = re.compile(r"^[A-Za-z_][\w.]*(?:Error|Exception|Exit|Interrupt|Warning)\b")
PY_EXCEPTION = re.compile(r"^[A-Za-z_][\w.]*(?:Error|Exception|Exit|Interrupt|Warning)\b(?::\s.*)?$|^[A-Za-z_][\w.]*:\s")
PY_BARE_EXCEPTION = re.compile(r"^(?:[A-Za-z_]\w*\.)*[A-Z]\w*$")  # StopIteration, mymodule.Failed: no message
EXIT_LINE = re.compile(r"Engine exit requested \(reason: .*\)|Commandlet->Main return this error code: -?\d+|"
                       r"Result: (?:Succeeded|Failed\b.*)|BUILD (?:SUCCESSFUL|FAILED)|AutomationTool exiting with ExitCode=-?\d+.*|"
                       r"UnrealBuildTool exited with .*|Total execution time: .*")
FOLD = [
    (re.compile(r"0x[0-9A-Fa-f]+"), "0x#"),
    (re.compile(r"[A-Za-z]:[\\/][^\s'\"]+"), "<path>"),
    (re.compile(r"/(?:Game|Engine|Script)/[^\s'\"]+"), "<package>"),
    (re.compile(r"\b\d+(?:\.\d+)?\b"), "#"),
]


def fold(message: str) -> str:
    for pattern, repl in FOLD:
        message = pattern.sub(repl, message)
    return message.strip()[:300]


def records(path: Path):
    """(line number, category, verbosity, message, source, line) for every line of the log."""
    apple_undefined = None  # inside Apple ld's "Undefined symbols for architecture ...:" block: the header's indentation
    with open(path, encoding="utf-8-sig", errors="replace") as handle:  # -sig: logs saved with a BOM
        for number, raw in enumerate(handle, 1):
            line = raw.rstrip("\r\n")
            if apple_undefined is not None:
                symbol = APPLE_SYMBOL.match(line)
                if symbol:
                    yield number, "Link", "Error", f"undefined symbol: {symbol.group('symbol')}", None, line
                    continue
                # the block's own lines ("      _main in main.o") are indented deeper than its header; the lines after it
                # ("ld: symbol(s) not found", "clang: error: linker command failed", indented or not) end it
                if line.strip() and len(line) - len(line.lstrip()) > apple_undefined and not LINKER_LINE.match(line) \
                        and not LINK_FAILURE.search(line):
                    yield number, "Link", "Log", line, None, line
                    continue
                apple_undefined = None
            if APPLE_UNDEFINED.match(line):
                apple_undefined = len(line) - len(line.lstrip())
                yield number, "Link", "Log", line.strip(), None, line  # the symbols below are the errors
                continue
            if line.startswith("{"):
                try:
                    obj = json.loads(line)
                except ValueError:
                    obj = None
                if isinstance(obj, dict):
                    verbosity = str(obj.get("verbosity") or obj.get("level") or "Log")
                    verbosity = {"information": "Display", "warning": "Warning", "error": "Error", "critical": "Fatal"}.get(verbosity.lower(), verbosity)
                    source = obj.get("file")
                    if source and obj.get("line"):
                        source = f"{source}:{obj['line']}"
                    # engine JSON records (-JsonStdOut, -JsonLog) carry the category as properties._channel.$text
                    props = obj.get("properties") if isinstance(obj.get("properties"), dict) else {}
                    channel = props.get("_channel")
                    category = obj.get("category") or (channel.get("$text") if isinstance(channel, dict) else channel) or "Json"
                    message = str(obj.get("message") or "")
                    if category != "Json" and message.startswith(f"{category}: "):
                        message = message[len(category) + 2:]
                    yield number, str(category), verbosity, message, source, line
                    continue
            tool = TOOL_LINE.match(line)
            if tool:
                severity = tool.group("severity")
                # the header tool writes "Error:"/"Warning:" (capitalised), compilers "error"/"fatal error"
                category = "UHT" if severity in ("Error", "Warning") else "Compile"
                verbosity = "Error" if "rror" in severity else "Warning"
                yield number, category, verbosity, tool.group("message"), f"{tool.group('path')}:{tool.group('line')}", line
                continue
            colon = COLON_LINE.match(line)
            if colon:
                severity = colon.group("severity")
                yield number, "Compile", "Error" if "error" in severity else "Warning", colon.group("message"), \
                    f"{colon.group('path')}:{colon.group('line')}", line
                continue
            linker = LINKER_LINE.match(line)
            if linker:
                yield number, "Link", "Error" if "error" in linker.group("severity") else "Warning", linker.group("message"), None, line
                continue
            match = TEXT_LINE.match(line)
            if match and line[:1].isspace() and not match.group("verbosity") and not match.group("category").startswith("Log"):
                match = None  # an indented "name: ..." is text (a Python source line such as "    retries: int = 3"), not a category
            failure = LINK_FAILURE.search(line)
            if failure and not (match and (match.group("verbosity") or match.group("category").startswith("Log"))) \
                    and not PY_NAMED_EXCEPTION.match(line.strip()):
                yield number, "Link", "Warning" if (failure.group("severity") or "").lower() == "warning" else "Error", line.strip(), \
                    None, line
                continue
            if match:
                yield number, match.group("category"), match.group("verbosity") or "Log", match.group("message"), None, line
            else:
                yield number, "", "Log", line, None, line


def digest(path: Path) -> dict:
    problems: dict[tuple, dict] = {}
    per_category = collections.Counter()
    markers, exits = [], []
    traceback = None  # an open Python traceback: {"first_line", "category", "frame", "last"}

    def add(level, category, message, number, source):
        key = (level, category, fold(message))
        entry = problems.setdefault(key, {"level": level, "category": category, "message": message.strip()[:300],
                                          "first_line": number, "count": 0, "source": source})
        entry["count"] += 1

    def close_traceback(tb, exception):
        frame = tb["frame"]
        text = (exception or "a Python traceback with no exception line") + \
            (f" (Python traceback; last frame in your code: {frame})" if frame else " (Python traceback)")
        add("error", tb["category"] or "Python", text, tb["first_line"], None)

    def lines_of(path):
        for number, category, verbosity, message, source, line in records(path):
            if "\n" in message and TRACEBACK not in message:
                # a JSON record whose message has line breaks is one error, not one per line
                message = " | ".join(part.strip() for part in message.splitlines() if part.strip())
            if "\n" in message:
                # a Python traceback in one record: walk it line by line like a text log; the lines before it ("Script
                # failed:") are context, not a second error
                start = message.index(TRACEBACK)
                for part in message[:start].splitlines():
                    yield number, category, "Log", part, source, part
                for part in message[start:].splitlines():
                    yield number, category, verbosity, part, source, part
            else:
                yield number, category, verbosity, message, source, line

    for number, category, verbosity, message, source, line in lines_of(path):
        if traceback is not None and not traceback["category"] and category and (
                (traceback["indent"] and line[:1].isspace()) or
                (not traceback["indent"] and traceback["frame"] is not None and not traceback["code"]
                 and category in ("Link", "Compile", "UHT"))):
            # inside an unprefixed traceback, an indented line (or, without indentation, the line right after a frame) is
            # a frame or its source line, even when it reads like a compiler, linker or log line
            # ("    raise RuntimeError('undefined symbol')")
            category, verbosity, message = "", "Log", line
        if category:
            per_category[category] += 1
        marker = UE_RUN.search(message)
        if marker:
            text = marker.group(0)
            markers.append((number, text if len(text) <= 200 else text[:197] + "..."))
        ended = EXIT_LINE.search(message) or (EXIT_LINE.search(f"{category}: {message}") if category else None)
        if ended:
            exits.append((number, ended.group(0)[:300]))
        stripped = message.strip()
        if stripped.startswith(TRACEBACK):
            if traceback is not None:
                close_traceback(traceback, traceback["last"])
            traceback = {"first_line": number, "category": category, "frame": None, "last": None, "code": False, "indent": False}
            continue
        # an unprefixed traceback (stderr, a plain text log) ends with "TypeError: ..." that reads as category + message;
        # an engine log line ("LogStreaming: Error: ...", a log verbosity or a Log category that names no exception) is
        # not that line: it closes the traceback below and is recorded on its own
        # (a known exception name always is, "ValueError: Error: file missing" included: its text comes from the raw line)
        engine_line = (verbosity != "Log" or category.startswith("Log")) and not PY_NAMED_EXCEPTION.match(category)
        unprefixed = line.strip() if category and traceback is not None and not traceback["category"] \
            and not engine_line else None
        if traceback is not None and unprefixed and PY_EXCEPTION.match(unprefixed):
            close_traceback(traceback, unprefixed)
            traceback = None
            continue
        if traceback is not None and category == traceback["category"]:
            if PY_FRAME.match(stripped):
                # the last frame outside Python's own library is the line to fix (json, encodings, ... are not)
                if not PY_LIBRARY.search(stripped) or traceback["frame"] is None:
                    traceback["frame"] = stripped
                traceback["last"], traceback["code"] = None, False
                # Python indents frames by two spaces and source lines by four; the exception line starts in column 0
                traceback["indent"] = message[:1].isspace()
                continue
            if not stripped or set(stripped) <= set("^~ "):
                continue  # a blank line or the ^^^ marker under the frame's source line
            if traceback["indent"]:
                # the indentation survived: an indented line is the frame's source line (also "    x: int = f()", which
                # reads like "Name: message"), and the first line in column 0 is the exception
                if message[:1].isspace():
                    if not traceback["code"] and traceback["frame"] is not None:
                        traceback["last"], traceback["code"] = stripped, True
                    continue
            elif not traceback["code"] and traceback["frame"] is not None and not PY_EXCEPTION.match(stripped) \
                    and not PY_BARE_EXCEPTION.match(stripped):
                # no indentation to go by: the line after a frame is its source line unless it reads as an exception
                # (a frame without a source line, such as File "<string>", is followed by the exception directly)
                traceback["last"], traceback["code"] = stripped, True
                continue
            # the exception line ends the traceback (also one named without a known suffix, such as StopIteration, which
            # follows the last frame's source line): one error, placed where the traceback starts; later lines are
            # independent records again
            close_traceback(traceback, stripped)
            traceback = None
            continue
        elif traceback is not None:
            close_traceback(traceback, traceback["last"])
            traceback = None
        if verbosity not in ("Fatal", "Error", "Warning") or message.startswith("[Callstack]") or not message.strip():
            continue  # callstack frames and blank error lines belong to the error before them
        add("error" if verbosity in ("Fatal", "Error") else "warning", category, message, number, source)
    if traceback is not None:
        close_traceback(traceback, traceback["last"])
    return {"log": str(path), "problems": problems, "per_category": per_category, "markers": markers, "exits": exits}


SELF_TEST = [
    # (log lines, expected errors as (category, start of message, source or None[, text in the message]), in
    # first-occurrence order)
    (["X:\\Work (x86)\\Game (Copy)\\Source\\Foo.cpp(12,5): error C2065: 'Bar': undeclared identifier"],
     [("Compile", "C2065: 'Bar'", "X:\\Work (x86)\\Game (Copy)\\Source\\Foo.cpp:12")]),
    (["/src/My Game (2)/Foo.cpp:7:3: error: no member named 'x'"], [("Compile", "no member named 'x'", "/src/My Game (2)/Foo.cpp:7")]),
    (["/usr/include/c++/v1/vector:123:5: error: no matching constructor"],
     [("Compile", "no matching constructor", "/usr/include/c++/v1/vector:123")]),
    (["lld-link: error: undefined symbol: Foo", "ld.lld: error: duplicate symbol: Bar", "ld: error: unable to find library -lz",
      "Link: error: cannot open output file", "LINK : fatal error LNK1181: cannot open input file 'Core.lib'",
      "X:\\Toolchain\\bin\\link.exe : fatal error LNK1104: cannot open file 'Game.dll'",
      "clang++: error: linker command failed with exit code 1 (use -v to see invocation)",
      "/usr/bin/clang++-18: error: no such file or directory: 'Main.o'", "collect2: error: ld returned 1 exit status",
      "Module.Core.cpp.obj : error LNK2019: unresolved external symbol Init referenced in function main"],
     [("Link", "undefined symbol: Foo", None), ("Link", "duplicate symbol: Bar", None), ("Link", "unable to find library", None),
      ("Link", "cannot open output file", None), ("Link", "LNK1181", None), ("Link", "LNK1104", None),
      ("Link", "linker command failed", None), ("Link", "no such file or directory", None), ("Link", "ld returned 1", None),
      ("Link", "LNK2019", None)]),
    (["/usr/bin/ld: Foo.o: in function `Bar()': Foo.cpp:(.text+0x1a): undefined reference to `Baz()'",
      "ld: symbol(s) not found for architecture arm64", "error LNK2001: unresolved external symbol Qux"],
     [("Link", "/usr/bin/ld: Foo.o", None), ("Link", "ld: symbol(s) not found", None), ("Link", "error LNK2001", None)]),
    (["LogPython: Error: Traceback (most recent call last):", 'LogPython: Error:   File "X:/Scripts/run.py", line 4, in <module>',
      "LogPython: Error:     retries: int = compute()", "LogPython: Error: ValueError: bad retries"],
     [("LogPython", "ValueError: bad retries", None)]),
    (["Traceback (most recent call last):", '  File "X:/Scripts/run.py", line 4, in <module>', "    retries: int = compute()",
      "ValueError: bad retries"], [("Python", "ValueError: bad retries", None)]),
    (["LogPython: Error: Traceback (most recent call last):", 'LogPython: Error:   File "<string>", line 1, in <module>',
      "LogPython: Error: StopIteration", "LogPython: Error: Failed to load /Game/Maps/Entry"],
     [("LogPython", "StopIteration", None), ("LogPython", "Failed to load", None)]),
    (["Traceback (most recent call last):", 'File "<string>", line 1, in <module>', "StopIteration",
      "LogPython: Error: Failed to load /Game/Maps/Entry"],
     [("Python", "StopIteration", None), ("LogPython", "Failed to load", None)]),
    (['{"time": "2026-11-05T20:00:00Z", "category": "LogLoad", "verbosity": "Error", "message": "Asset failed:\\n  reason one\\n  reason two"}'],
     [("LogLoad", "Asset failed: | reason one | reason two", None)]),
    (["  LogInit: Display: starting", "LogStreaming: Error: Couldn't find file /Game/Foo"],
     [("LogStreaming", "Couldn't find file", None)]),
    (["Core.o: multiply defined symbol _Tick", "X:\\Program Files\\LLVM\\bin\\lld-link.exe: error: undefined symbol: Spaced",
      "[2026.11.05-21.00.00:000][  0]lld-link: error: undefined symbol: Stamped"],
     [("Link", "Core.o: multiply defined", None), ("Link", "undefined symbol: Spaced", None),
      ("Link", "undefined symbol: Stamped", None)]),
    (['{"category": "LogPython", "verbosity": "Error", "message": "Script failed:\\nTraceback (most recent call last):\\n'
      '  File \\"X:/Scripts/run.py\\", line 2, in <module>\\n    main()\\nValueError: bad input"}'],
     [("LogPython", "ValueError: bad input", None)]),
    (["Traceback (most recent call last):", '  File "X:/Game/main.py", line 3, in <module>', "    main()",
      '  File "X:/Game/lib/tools/run.py", line 9, in main',
      "    data = json.loads(text)", '  File "X:/Engine/Binaries/ThirdParty/Python3/Win64/Lib/json/__init__.py", line 346, in loads',
      "    return _default_decoder.decode(s)", "json.decoder.JSONDecodeError: Expecting value: line 1 column 1 (char 0)"],
     [("Python", "json.decoder.JSONDecodeError", None, "X:/Game/lib/tools/run.py")]),
    (["Traceback (most recent call last):", '  File "X:/Scripts/run.py", line 4, in <module>',
      '    raise RuntimeError("undefined symbol in plugin")', "RuntimeError: undefined symbol in plugin"],
     [("Python", "RuntimeError: undefined symbol in plugin", None)]),
    (["Undefined symbols for architecture arm64:", '  "_FooInit", referenced from:', "      _main in main.o",
      "ld: symbol(s) not found for architecture arm64", "clang++: error: linker command failed with exit code 1"],
     [("Link", "undefined symbol: _FooInit", None), ("Link", "ld: symbol(s) not found", None),
      ("Link", "linker command failed", None)]),
    (["Traceback (most recent call last):", '  File "X:/Scripts/run.py", line 4, in <module>', "    main()",
      "LogStreaming: Error: Couldn't find file /Game/Foo", "ValueError: later"],
     [("Python", "main()", None), ("LogStreaming", "Couldn't find file", None)]),
    (["  Undefined symbols for architecture arm64:", '    "_BarInit", referenced from:', "        _main in main.o",
      "  ld: symbol(s) not found for architecture arm64", "  clang: error: linker command failed with exit code 1"],
     [("Link", "undefined symbol: _BarInit", None), ("Link", "ld: symbol(s) not found", None),
      ("Link", "linker command failed", None)]),
    (["Traceback (most recent call last):", '  File "X:/Scripts/run.py", line 4, in <module>', "    load()",
      "ValueError: Error: file missing", "LogStreaming: Error: Couldn't find file /Game/Foo"],
     [("Python", "ValueError: Error: file missing", None), ("LogStreaming", "Couldn't find file", None)]),
    (["Traceback (most recent call last):", 'File "X:/Scripts/run.py", line 4, in <module>',
      'raise RuntimeError("undefined symbol in plugin")', "RuntimeError: undefined symbol in plugin"],
     [("Python", "RuntimeError: undefined symbol in plugin", None)]),
]


def self_test() -> int:
    """Runs the digest over the sample lines above; prints each case's result and returns 0 when all pass."""
    import tempfile
    failures = 0
    with tempfile.TemporaryDirectory() as folder:
        for index, (lines, expected) in enumerate(SELF_TEST, 1):
            log = Path(folder) / f"case{index}.log"
            log.write_text("\n".join(lines) + "\n", encoding="utf-8")
            problems = digest(log)["problems"].values()
            errors = sorted((v for v in problems if v["level"] == "error"), key=lambda v: v["first_line"])
            got = [(v["category"], v["message"], v["source"]) for v in errors]
            ok = len(got) == len(expected) and all(
                g[0] == e[0] and g[1].startswith(e[1]) and g[2] == e[2] and (len(e) < 4 or e[3] in g[1])
                for g, e in zip(got, expected))
            failures += not ok
            print(f"{'PASS' if ok else 'FAIL'} case {index}: {lines[0][:70]}")
            if not ok:
                print(f"  expected {expected}\n  got      {got}")
    print(f"self-test: {len(SELF_TEST) - failures} of {len(SELF_TEST)} cases pass")
    return 1 if failures else 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("log", type=Path, nargs="?")
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--top", type=int, default=20)
    parser.add_argument("--json", action="store_true", help="print the digest as one JSON object")
    parser.add_argument("--self-test", action="store_true", help="run the built-in sample lines and check the digest")
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    if args.log is None:
        parser.error("a log is required (or --self-test)")
    if not args.log.is_file():
        print(f"no such log: {args.log}", file=sys.stderr)
        return 2
    result = digest(args.log)
    problems = result["problems"]
    if args.baseline:
        if not args.baseline.is_file():
            print(f"no such baseline: {args.baseline}", file=sys.stderr)
            return 2
        known = set(digest(args.baseline)["problems"])
        problems = {key: value for key, value in problems.items() if key not in known}
    errors = sorted((v for v in problems.values() if v["level"] == "error"), key=lambda v: (v["first_line"]))
    warnings = sorted((v for v in problems.values() if v["level"] == "warning"), key=lambda v: (-v["count"], v["first_line"]))
    if args.json:
        print(json.dumps({"log": result["log"], "new_only": bool(args.baseline), "errors": errors, "warnings": warnings,
                          "flood": result["per_category"].most_common(args.top), "markers": result["markers"],
                          "exits": result["exits"][-5:]}, indent=1))
        return 1 if errors else 0
    print(f"{result['log']}: {sum(v['count'] for v in errors)} error line(s) in {len(errors)} distinct, "
          f"{sum(v['count'] for v in warnings)} warning line(s) in {len(warnings)} distinct"
          + (" (new against the baseline)" if args.baseline else ""))
    for title, items in (("errors (first occurrence order)", errors), ("warnings (most frequent first)", warnings[: args.top])):
        if items:
            print(f"\n{title}:")
        for v in items:
            where = f" [{v['source']}]" if v["source"] else ""
            print(f"  {v['count']:6d}x  line {v['first_line']:7d}  {v['category']}: {v['message']}{where}")
    total = sum(result["per_category"].values()) or 1
    print("\nflood (lines per category):")
    for category, count in result["per_category"].most_common(min(args.top, 10)):
        print(f"  {count:8d}  {100 * count / total:5.1f} %  {category}")
    if result["markers"]:
        print("\nmarkers:")
        for number, text in result["markers"][-args.top:]:
            print(f"  line {number:7d}  {text}")
    if result["exits"]:
        print("\nexit (the process's own words; check them against its exit code):")
        for number, text in result["exits"][-5:]:
            print(f"  line {number:7d}  {text}")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
