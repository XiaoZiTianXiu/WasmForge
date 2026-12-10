"""The trim log scan: what a cut broke, from a run's log against a baseline run of the same stage and fixture.

  trim_logscan.py <run.log> [--baseline <baseline.log>] [--patterns <extra.txt>] [--json <out.json>] [--md <out.md>]
                  [--allow <regex> ...]

Each log line is normalised (timestamps, frame counters, addresses, pointers, numbers in brackets) and matched against the
pattern table below. Without a baseline every hit is reported; with one, only lines (normalised) that the baseline does
not have, plus "identity" lines whose value changed (the active device profile, scalability levels, audio and texture
formats, the RHI and shader platform). Exit 1 when a failing pattern has new hits or an identity line changed, else 0.

Patterns can be extended with --patterns (lines `fail|warn <name> <regex>`); --allow drops matching lines (known noise).
Shipping writes no log unless the target keeps logging: scan a Development stage of the same cook.
"""
import argparse
import json
import os
import re
import sys

FAIL, WARN = 'fail', 'warn'
PATTERNS = [
    (FAIL, 'plugin module missing', r"failed to load because module '?.*'? could not be (found|loaded)|Plugin '.*' failed to load"),
    (FAIL, 'module not found', r"(LoadModuleChecked|GetModuleChecked).*(failed|not found|could not)|ModuleManager: Unable to load module"),
    (FAIL, 'package missing', r"Couldn't find file for package|Missing Dependency|Unable to load package|Failed to load package|"
                              r"LoadPackage: SkipPackage|Failed import|Package .* is missing"),
    (FAIL, 'class or struct missing', r"Missing script class|Struct type unknown|Class '?[\w/.]+'? not found|"
                                      r"CDO .* not found|Failed to find (class|struct|object)|Can't find (class|struct|object)"),
    (FAIL, 'stripped native hit', r"UHT_STRIPPED_NATIVE"),
    (FAIL, 'missing global shader', r"Missing global shader|GlobalShaderRequest MISSING|Failed to find shader map|"
                                    r"Missing cached shader map"),
    (FAIL, 'assert or fatal', r"Assertion failed|Fatal error|LogWindows: Error: === Critical error|Unhandled Exception|"
                              r"appError called|Ensure condition failed"),
    (WARN, 'default material', r"Default Material will be used|using default material|missing usage flag|"
                               r"bUsedWith\w+ not set"),
    (WARN, 'slate resource missing', r"Could not find file for Slate resource|Slate: .* not found"),
    (WARN, 'config object missing', r"Failed to find object .* in config|FindConsoleVariable.*(null|not found)"),
    (WARN, 'audio decode', r"(Failed|Error).*(decode|decoder|codec)|Unsupported (audio|sound) format"),
    (WARN, 'trim summary', r"LogTrim"),
    (WARN, 'error line', r"\bError:"),
]
IDENTITY = [
    ('device profile', r"(Active device profile|Going up to parent DeviceProfile|Selected Device Profile|"
                       r"DeviceProfile .* active)[: ]*\[?([^\]\r\n]*)"),
    ('scalability', r"(Scalability.*(Quality|Level))[: =]*(.*)"),
    ('RHI', r"(Using RHI|RHI = |Selected RHI|LogRHI: .*Initialized)\s*(.*)"),
    ('shader platform', r"(Shader platform|ShaderPlatform|MaxShaderPlatform)[: =]*(\S+)"),
    ('audio format', r"(AudioMixer.*(format|Format)|Audio (Format|format)|PlatformFormat)[: =]*(.*)"),
]
_NORM = [
    (re.compile(r'^\[[^\]]*\]\[\s*\d+\]'), ''),  # [2026.10.31-10.00.00:123][  0]
    (re.compile(r'^\[[^\]]*\]'), ''),
    (re.compile(r'\b0x[0-9a-fA-F]+\b'), '0x#'),
    (re.compile(r'\b\d+(\.\d+)?\s*(ms|s|MB|KB|kB|bytes|%)\b'), '#\\2'),
    (re.compile(r'\b[0-9A-F]{8}-?[0-9A-F]{4}-?[0-9A-F]{4}-?[0-9A-F]{4}-?[0-9A-F]{12}\b'), 'GUID'),
    (re.compile(r'\b\d{4}\.\d{2}\.\d{2}-\d{2}\.\d{2}\.\d{2}\b'), 'DATE'),
    (re.compile(r'\s+'), ' '),
]


def norm(line):
    s = line.rstrip('\r\n')
    for rx, rep in _NORM:
        s = rx.sub(rep, s)
    return s.strip()


def load_patterns(extra):
    pats = [(sev, name, re.compile(rx, re.I)) for sev, name, rx in PATTERNS]
    if extra:
        for line in open(extra, encoding='utf-8-sig'):
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            sev, name, rx = line.split(None, 2)
            pats.insert(0, (sev.lower(), name, re.compile(rx, re.I)))
    return pats


def scan(path, pats, allow):
    hits = {}
    ident = {}
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            if any(a.search(line) for a in allow):
                continue
            for name, rx in IDENTITY:
                m = re.search(rx, line, re.I)
                if m and name not in ident:
                    ident[name] = norm(m.group(0))
            for sev, name, rx in pats:
                if rx.search(line):
                    n = norm(line)
                    hits.setdefault((sev, name), {}).setdefault(n, 0)
                    hits[(sev, name)][n] += 1
                    break
    return hits, ident


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('log')
    ap.add_argument('--baseline')
    ap.add_argument('--patterns')
    ap.add_argument('--allow', nargs='*', default=[])
    ap.add_argument('--json')
    ap.add_argument('--md')
    ap.add_argument('--max-lines', type=int, default=20)
    a = ap.parse_args()
    pats = load_patterns(a.patterns)
    allow = [re.compile(x, re.I) for x in a.allow]
    hits, ident = scan(a.log, pats, allow)
    base_hits, base_ident = (scan(a.baseline, pats, allow) if a.baseline else ({}, {}))
    rows = []
    failed = False
    for (sev, name), lines in sorted(hits.items(), key=lambda x: (x[0][0] != FAIL, x[0][1])):
        base = base_hits.get((sev, name), {})
        new = {l: c for l, c in lines.items() if l not in base}
        if not new:
            continue
        rows.append({'severity': sev, 'pattern': name, 'new_lines': len(new), 'new_hits': sum(new.values()),
                     'examples': sorted(new, key=lambda l: -new[l])[:a.max_lines]})
        failed |= sev == FAIL
    changed = []
    if a.baseline:
        for k in set(ident) | set(base_ident):
            if ident.get(k) and base_ident.get(k) and ident.get(k) != base_ident.get(k):
                changed.append({'identity': k, 'baseline': base_ident.get(k), 'run': ident.get(k)})
        failed |= bool(changed)
    rep = {'tool': 'trim_logscan.py', 'log': os.path.abspath(a.log),
           'baseline': os.path.abspath(a.baseline) if a.baseline else None, 'verdict': 'FAIL' if failed else 'PASS',
           'findings': rows, 'identity': ident, 'identity_changed': changed}
    L = ['# Log scan: %s' % os.path.basename(a.log), '',
         '- Verdict: **%s**%s.' % (rep['verdict'], (' (against `%s`)' % os.path.basename(a.baseline)) if a.baseline else
                                    ' (no baseline: every hit counts)'), '']
    for r in rows:
        L.append('- [%s] %s: %d new lines (%d hits)' % (r['severity'], r['pattern'], r['new_lines'], r['new_hits']))
        L += ['  - `%s`' % e[:240] for e in r['examples'][:5]]
    for c in changed:
        L.append('- [fail] identity changed: %s: `%s` -> `%s`' % (c['identity'], c['baseline'], c['run']))
    if ident:
        L += ['', 'Identity lines: ' + '; '.join('%s = `%s`' % (k, v[:120]) for k, v in sorted(ident.items()))]
    md = '\n'.join(L) + '\n'
    if a.json:
        os.makedirs(os.path.dirname(os.path.abspath(a.json)), exist_ok=True)
        json.dump(rep, open(a.json, 'w', encoding='utf-8', newline='\n'), indent=1)
    if a.md:
        os.makedirs(os.path.dirname(os.path.abspath(a.md)), exist_ok=True)
        open(a.md, 'w', encoding='utf-8', newline='\n').write(md)
    print(md)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
