"""The used set of a game from asset read logs: merge runs, split by phase, and list what was never read.

Read logs come from a build with the target define UE_ENABLE_ASSET_READ_LOGGER=1, run with -LogAssetReads[=<file.csv>]
(columns AssetPath, MountPoint, ContainerType, ChunkID, ContainerName, SizeBytes, LoadTimestamp, Thread). Take them
from rendered runs that exercise every map, menu, input and HUD state on a full-content build: a null-RHI run never
builds the HUD, and a build that already lacks content cannot show that it is needed.

  trim_usedset.py merge <run1.csv> <run2.csv> ... --out <usedset.tsv> [--md <out.md>]
      One row per package: runs that read it, first read time (min and median over runs), bytes (largest SizeBytes),
      containers. Writes the used set (all packages read in any run) as a TSV.
  trim_usedset.py phases <usedset.tsv> --interactive-s <t> [--margin-s 5] [--all-runs] --boot <boot.txt> --late <late.txt>
      Boot set: packages first read before the interactive time plus a margin (the read logger slows the game thread
      and shifts loads late: keep a margin of seconds); late set: the rest of the used set. The late list is the input of
      a late chunk (Asset Manager chunk rules, or PackageChunkListFiles where the engine has it). --all-runs keeps a
      package in the boot set only when every run read it before the cut.
  trim_usedset.py neverread <packages.tsv.gz> <usedset.tsv> [--keep <rules.txt>] [--out <neverread.tsv>] [--md <out.md>]
      Cooked packages (trim_report.py's per-package table) that no run read, minus keep rules (one regex per line,
      matched against the package name: identity sounds, rare maps, error and fallback assets). Candidates only:
      "never read" proves nothing until a run that exercises the area says so.
"""
import argparse
import collections
import csv
import gzip
import os
import re
import statistics
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from trimlib import common  # noqa: E402


def norm_package(path):
    p = path.strip().replace('\\', '/')
    p = re.sub(r'\.(uasset|umap|ubulk|uptnl|uexp|m\.ubulk|o\.ubulk)$', '', p)
    if '.' in p.rsplit('/', 1)[-1] and p.startswith('/'):
        p = p.rsplit('.', 1)[0]  # /Game/Pkg.Object -> /Game/Pkg
    return p


def read_log(path):
    rows = {}
    with open(path, encoding='utf-8-sig', errors='replace', newline='') as f:
        for r in csv.reader(f):
            if len(r) < 7 or r[0] == 'AssetPath' or r[0].startswith('#'):
                continue
            try:
                size = int(r[5])
                t = float(r[6])
            except ValueError:
                continue
            p = norm_package(r[0])
            cur = rows.get(p)
            if cur is None or t < cur['t']:
                rows[p] = {'t': t, 'size': max(size, cur['size'] if cur else 0), 'container': r[4]}
            else:
                cur['size'] = max(cur['size'], size)
    return rows


def merge(a):
    runs = [read_log(p) for p in a.logs]
    allp = collections.defaultdict(lambda: {'runs': 0, 'times': [], 'size': 0, 'containers': set()})
    for run in runs:
        for p, r in run.items():
            e = allp[p]
            e['runs'] += 1
            e['times'].append(r['t'])
            e['size'] = max(e['size'], r['size'])
            e['containers'].add(r['container'])
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('# trim_usedset.py merge of %d runs: %s\n' % (len(runs), ', '.join(a.logs)))
        f.write('# runs=%d\n' % len(runs))
        f.write('package\truns\tfirst_min_s\tfirst_median_s\tbytes\tcontainers\tfirst_max_s\n')
        for p, e in sorted(allp.items(), key=lambda x: min(x[1]['times'])):
            f.write('%s\t%d\t%.3f\t%.3f\t%d\t%s\t%.3f\n' % (p, e['runs'], min(e['times']), statistics.median(e['times']),
                                                         e['size'], ','.join(sorted(e['containers'])), max(e['times'])))
    every = sum(1 for e in allp.values() if e['runs'] == len(runs))
    L = ['# Used set (%d runs)' % len(runs), '',
         '- %d packages read in any run, %d in every run; %s MB (read-log SizeBytes, which omit bulk data).' % (
             len(allp), every, common.mb(sum(e['size'] for e in allp.values()))),
         '- Per run: ' + ', '.join('%s %d' % (os.path.basename(p), len(r)) for p, r in zip(a.logs, runs)), '']
    md = '\n'.join(L) + '\n'
    if a.md:
        common.write_text(a.md, md)
    print(md)
    return 0


def read_usedset(path, with_runs=False):
    out = {}
    runs = None
    with open(path, encoding='utf-8') as f:
        for line in f:
            if line.startswith('# runs='):
                runs = int(line.split('=', 1)[1])
                continue
            if line.startswith('#') or line.startswith('package\t'):
                continue
            p = line.rstrip('\n').split('\t')
            out[p[0]] = {'runs': int(p[1]), 'min': float(p[2]), 'median': float(p[3]), 'bytes': int(p[4]),
                         'max': float(p[6]) if len(p) > 6 else None}
    return (out, runs) if with_runs else out


def phases(a):
    us, n_runs = read_usedset(a.usedset, with_runs=True)
    cut = a.interactive_s + a.margin_s
    if a.all_runs and (n_runs is None or any(e['max'] is None for e in us.values())):
        raise SystemExit('phases --all-runs needs a used set written by this version of merge (run count and max column)')
    boot, late = [], []
    for p, e in us.items():
        # --all-runs: every merged run read it, and the latest of those first reads is before the cut
        t = e['max'] if a.all_runs else e['min']
        if t <= cut and (not a.all_runs or e['runs'] == n_runs):
            boot.append(p)
        else:
            late.append(p)
    for path, items, title in ((a.boot, boot, 'boot set'), (a.late, late, 'late set')):
        common.write_text(path, '# %s: interactive %.1f s + margin %.1f s (trim_usedset.py phases)\n' % (
            title, a.interactive_s, a.margin_s) + '\n'.join(sorted(items)) + '\n')
    print('boot %d packages (%s MB read-log bytes), late %d (%s MB)' % (
        len(boot), common.mb(sum(us[p]['bytes'] for p in boot)), len(late), common.mb(sum(us[p]['bytes'] for p in late))))
    return 0


def neverread(a):
    used = {p.lower() for p in read_usedset(a.usedset)}
    keep = []
    if a.keep:
        for line in open(a.keep, encoding='utf-8-sig'):
            line = line.split('#')[0].strip()
            if line:
                keep.append(re.compile(line, re.I))
    rows = []
    kept = 0
    with gzip.open(a.packages, 'rt', encoding='utf-8') as f:
        next(f)
        for line in f:
            p = line.rstrip('\n').split('\t')
            name, cls = p[1], p[2]
            size = int(p[5]) + int(p[6])
            if name.lower() in used:
                continue
            if any(k.search(name) for k in keep):
                kept += 1
                continue
            rows.append((name, cls, size))
    rows.sort(key=lambda r: -r[2])
    if a.out:
        common.write_text(a.out, 'package\tclass\tbytes\n' + ''.join('%s\t%s\t%d\n' % r for r in rows))
    by = collections.Counter()
    for _, c, s in rows:
        by[c] += s
    L = ['# Never read (candidates)', '',
         '- %d cooked packages no run read (%s MB stored), after %d kept by rules.' % (
             len(rows), common.mb(sum(r[2] for r in rows)), kept), '']
    L += common.md_table(['Class', 'MB'], [(c, common.mb(v)) for c, v in by.most_common()], 'lr')
    L += ['']
    L += common.md_table(['MB', 'Class', 'Package'], [(common.mb(s), c, n) for n, c, s in rows[:50]], 'rll')
    md = '\n'.join(L) + '\n'
    if a.md:
        common.write_text(a.md, md)
    print(md)
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    m = sub.add_parser('merge')
    m.add_argument('logs', nargs='+')
    m.add_argument('--out', required=True)
    m.add_argument('--md')
    p = sub.add_parser('phases')
    p.add_argument('usedset')
    p.add_argument('--interactive-s', type=float, required=True)
    p.add_argument('--margin-s', type=float, default=5.0)
    p.add_argument('--all-runs', action='store_true')
    p.add_argument('--boot', required=True)
    p.add_argument('--late', required=True)
    n = sub.add_parser('neverread')
    n.add_argument('packages')
    n.add_argument('usedset')
    n.add_argument('--keep')
    n.add_argument('--out')
    n.add_argument('--md')
    a = ap.parse_args()
    return {'merge': merge, 'phases': phases, 'neverread': neverread}[a.cmd](a)


if __name__ == '__main__':
    sys.exit(main())
