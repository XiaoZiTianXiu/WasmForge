"""The cook dry run: what a cook would include, why, and how two lists differ.

Produce the log with the stock cooker (no cooking happens):
  UnrealEditor-Cmd.exe <p>.uproject -run=cook -targetplatform=<Platform> -CookList [-showrejected] -cookshowinstigators
      [-map=<maps>] [-SkipSoftReferences] [...] -unattended -nopause -nosplash -nullrhi > cooklist.log
Each package prints `LogCookList: Display: [Rejected: ]<package>[, Instigator: <kind>: <referencer>]`.

  trim_cooklist.py parse <cooklist.log> [--json <out.json>] [--md <out.md>] [--packages <trim_report .packages.tsv.gz>]
      Counts by mount and folder, instigator kinds (hard dependency, soft dependency, always-cook lists, startup packages,
      the asset manager, ...), and the top referencers; with --packages, the stored bytes of each listed package from a
      previous stage of the same project (prediction by class and folder; packages new to the list show as unknown).
  trim_cooklist.py why <cooklist.log> <package>
      The instigator chain of one package (each step is the referencer's own instigator), up to the root reason.
  trim_cooklist.py diff <old.log> <new.log> [--md <out.md>]
      Packages added and removed between two dry runs (after a config or scope change), grouped by folder.
"""
import argparse
import collections
import gzip
import re
import sys
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from trimlib import common  # noqa: E402

_LINE = re.compile(r'LogCookList:\s*(?:Display:\s*)?(Rejected:\s*)?(/[^,\s]+)(?:,\s*Instigator:\s*(.*))?$')


def parse_log(path):
    rows = {}
    with open(path, encoding='utf-8-sig', errors='replace') as f:
        for line in f:
            m = _LINE.search(line.rstrip())
            if not m:
                continue
            inst = (m.group(3) or '').strip()
            kind, _, ref = inst.partition(':')
            rows[m.group(2)] = {'rejected': bool(m.group(1)), 'kind': kind.strip() or '(none)',
                                'referencer': ref.strip()}
    return rows


def folder(name, depth):
    return '/'.join(name.split('/')[:depth + 1])


def parse(a):
    rows = parse_log(a.log)
    sizes = {}
    if a.packages:
        with gzip.open(a.packages, 'rt', encoding='utf-8') as f:
            next(f)
            for line in f:
                p = line.rstrip('\n').split('\t')
                sizes[p[1].lower()] = (p[2], int(p[5]) + int(p[6]))
    cooked = {p: r for p, r in rows.items() if not r['rejected']}
    kinds = collections.Counter(r['kind'] for r in cooked.values())
    refs = collections.Counter(r['referencer'] for r in cooked.values() if r['referencer'])
    f2 = collections.Counter(folder(p, 2) for p in cooked)
    fbytes = collections.Counter()
    cbytes = collections.Counter()
    unknown = 0
    for p in cooked:
        s = sizes.get(p.lower())
        if s:
            fbytes[folder(p, 2)] += s[1]
            cbytes[s[0]] += s[1]
        else:
            unknown += 1
    rep = common.meta('trim_cooklist.py parse', log=os.path.abspath(a.log), cooked=len(cooked),
                      rejected=len(rows) - len(cooked), kinds=dict(kinds), top_referencers=refs.most_common(40),
                      folders=f2.most_common(80), predicted_bytes=sum(fbytes.values()) if sizes else None,
                      predicted_unknown=unknown if sizes else None, predicted_by_class=dict(cbytes))
    L = ['# Cook list: %s' % os.path.basename(a.log), '',
         '- %d packages would cook, %d rejected.' % (len(cooked), len(rows) - len(cooked))]
    if sizes:
        L.append('- Predicted from the earlier stage: %s MB stored for the packages it had; %d packages new (unknown size).'
                 % (common.mb(sum(fbytes.values())), unknown))
    L += ['', '## Instigator kinds', '']
    L += common.md_table(['Kind', 'Packages'], kinds.most_common(), 'lr')
    L += ['', '## Top referencers (what pulls packages in)', '']
    L += common.md_table(['Referencer', 'Packages'], refs.most_common(30), 'lr')
    L += ['', '## Folders (depth 2)', '']
    L += common.md_table(['Folder', 'Packages', 'Predicted MB'],
                         [(k, v, common.mb(fbytes[k]) if sizes else '') for k, v in f2.most_common(40)], 'lrr')
    md = '\n'.join(L) + '\n'
    if a.json:
        common.write_json(a.json, rep)
    if a.md:
        common.write_text(a.md, md)
    print(md)
    return 0


def why(a):
    rows = parse_log(a.log)
    p = a.package
    seen = set()
    chain = []
    while p and p in rows and p not in seen:
        seen.add(p)
        r = rows[p]
        chain.append('%s [%s%s]' % (p, r['kind'], ', rejected' if r['rejected'] else ''))
        p = r['referencer'].split('.')[0] if r['referencer'].startswith('/') else None
    if not chain:
        print('%s is not in the cook list' % a.package)
        return 1
    if p and p not in rows:
        chain.append(p + ' [not in the list]')
    print('\n  <- '.join(chain))
    return 0


def diff(a):
    old = {p for p, r in parse_log(a.old).items() if not r['rejected']}
    new = {p for p, r in parse_log(a.new).items() if not r['rejected']}
    add, rem = sorted(new - old), sorted(old - new)
    L = ['# Cook list diff', '', '- old %d, new %d: %d added, %d removed.' % (len(old), len(new), len(add), len(rem)), '']
    for title, items in (('Added', add), ('Removed', rem)):
        c = collections.Counter(folder(p, 2) for p in items)
        L += ['## %s by folder' % title, '']
        L += common.md_table(['Folder', 'Packages'], c.most_common(40), 'lr')
        L.append('')
    md = '\n'.join(L) + '\n'
    if a.md:
        common.write_text(a.md, md)
    print(md)
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('parse')
    p.add_argument('log')
    p.add_argument('--json')
    p.add_argument('--md')
    p.add_argument('--packages')
    w = sub.add_parser('why')
    w.add_argument('log')
    w.add_argument('package')
    d = sub.add_parser('diff')
    d.add_argument('old')
    d.add_argument('new')
    d.add_argument('--md')
    a = ap.parse_args()
    return {'parse': parse, 'why': why, 'diff': diff}[a.cmd](a)


if __name__ == '__main__':
    sys.exit(main())
