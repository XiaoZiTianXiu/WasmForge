"""Hard-reference closure of a root set in a cooked stage, and who keeps a package.

  trim_closure.py closure <stage or Paks dir> --roots <names.txt|/Game/Map,...> [--deps <packages.deps.csv>]
                  [--out <closure.txt>] [--md <out.md>]
  trim_closure.py why <stage or Paks dir> <package> [--roots ...] [--deps ...]

The graph is read from the cooked containers: each IoStore container header lists every package's hard imports
(imported package ids), and the directory index names the packages. Soft references are not in it: a package that is only
soft-referenced (a map list, a soft class pointer in config) must be a root, or a cook with -SkipSoftReferences drops it.
Where the engine writes the package dependency export (`-csv=<dir> -PackageDepsCsv` at staging; a 5.9 trim feature when
present) pass it with --deps: it adds soft and optional-segment edges (columns PackageId, DepPackageId, DepType).

closure: the packages a root set needs by hard references, their stored bytes, and what is cooked but outside the
closure (candidates for never-cook rules; each needs a run that exercises its area before it is cut).
why: the shortest hard-reference chain from any root to <package> ("who keeps it").
"""
import argparse
import collections
import csv
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from trimlib import common, iostore as io  # noqa: E402

unknown = []  # containers whose header could not be read


def find_paks(path):
    if os.path.basename(path) == 'Paks':
        return path
    for root, dirs, files in os.walk(path):
        if os.path.basename(root) == 'Paks' and any(f.endswith('.utoc') for f in files):
            return root
    raise SystemExit('no Paks folder with .utoc files under ' + path)


def load_graph(paks, deps=None):
    global unknown
    unknown = []
    names = {}
    sizes = collections.Counter()
    edges = collections.defaultdict(set)
    kinds = collections.Counter()
    for f in sorted(os.listdir(paks)):
        if not f.endswith('.utoc'):
            continue
        t = io.Toc(os.path.join(paks, f))
        if t.encrypted:
            continue
        rd = io.Reader(t)
        for i in range(t.entry_count):
            ty = t.chunk_type(i)
            if ty in io.PKG_TYPES:
                pid = t.package_id(i)
                sizes[pid] += t.stored_size(i)
                fn = t.files.get(i) if t.files else None
                if fn and (ty == 1 or pid not in names):
                    names[pid] = io.package_name(fn)
        try:
            _ids, imports = io.container_header(rd, t)
        except io.ContainerHeaderError as e:
            if t.entry_count and any(t.chunk_type(i) in io.PKG_TYPES for i in range(t.entry_count)):
                unknown.append(str(e))
            imports = {}
        for pid, imps in imports.items():
            edges[pid].update(imps)
            kinds['hard'] += len(imps)
        rd.close()
    by_name = {n.lower(): pid for pid, n in names.items()}
    if deps:
        with open(deps, encoding='utf-8-sig', newline='') as fh:
            for r in csv.DictReader(fh):
                keys = {(k or '').strip().lower(): (v or '').strip() for k, v in r.items()}
                kind = (keys.get('deptype') or keys.get('kind') or keys.get('type') or 'dep').lower()
                if 'packageid' in keys and 'deppackageid' in keys:
                    # the engine's export (IoStore -csv=<dir> -PackageDepsCsv): PackageId,DepPackageId,DepType in hex
                    try:
                        src_id, dst_id = int(keys['packageid'], 16), int(keys['deppackageid'], 16)
                    except ValueError:
                        continue
                    if kind == 'hard':
                        continue  # already in the container headers
                    edges[src_id].add(dst_id)
                    kinds[kind] += 1
                    continue
                src = keys.get('package') or keys.get('packagename') or keys.get('source')
                dst = keys.get('dependency') or keys.get('dependencyname') or keys.get('target')
                if src and dst and src.lower() in by_name and dst.lower() in by_name:
                    edges[by_name[src.lower()]].add(by_name[dst.lower()])
                    kinds[kind] += 1
    return names, sizes, edges, by_name, kinds


def read_roots(spec, by_name):
    items = []
    if os.path.exists(spec):
        for line in open(spec, encoding='utf-8-sig'):
            line = line.split('#')[0].strip()
            if line:
                items.append(line)
    else:
        items = [x.strip() for x in spec.split(',') if x.strip()]
    roots, missing = [], []
    for r in items:
        pid = by_name.get(r.lower())
        (roots if pid is not None else missing).append(pid if pid is not None else r)
    return roots, missing


def map_parts(names, roots_names):
    """World Partition cells and external actors of the root maps (<Map>/_Generated_/..., __ExternalActors__/<Map>/...):
    streamed by the map at run time, never hard-imported by it."""
    out = []
    for pid, n in names.items():
        for r in roots_names:
            base, _, leaf = r.rpartition('/')
            if n.startswith(r + '/_Generated_/') or ('/__ExternalActors__/' in n and n.split('/__ExternalActors__/')[1]
                                                     .startswith(r.split('/', 2)[2] if r.count('/') >= 2 else leaf)) \
                    or ('/__ExternalObjects__/' in n and leaf in n):
                out.append(pid)
                break
    return out


def ini_roots(dirs, by_name):
    """Package paths named in config files (engine and project Config, plugin Config): the engine and the game load them
    by name (default materials, blue-noise and lookup textures, fonts), so no package imports them."""
    import re
    rx = re.compile(r'(/(?:Engine|Game|[A-Z][A-Za-z0-9_]*)/[A-Za-z0-9_/.\-]+)')
    found = set()
    for d in dirs:
        for root, _, files in os.walk(d):
            for f in files:
                if f.lower().endswith('.ini'):
                    try:
                        text = open(os.path.join(root, f), encoding='utf-8-sig', errors='replace').read()
                    except OSError:
                        continue
                    for m in rx.findall(text):
                        p = m.split('.')[0].rstrip('/')
                        if p.lower() in by_name:
                            found.add(by_name[p.lower()])
    return sorted(found)


def closure(a):
    paks = find_paks(a.stage)
    names, sizes, edges, by_name, kinds = load_graph(paks, a.deps)
    roots, missing = read_roots(a.roots, by_name)
    root_names = [names[r] for r in roots if r in names]
    extra = map_parts(names, root_names)
    cfg = ini_roots(a.ini or [], by_name)
    roots = list(dict.fromkeys(roots + extra + cfg))
    seen = set()
    stack = list(roots)
    while stack:
        p = stack.pop()
        if p in seen:
            continue
        seen.add(p)
        stack.extend(d for d in edges.get(p, ()) if d not in seen)
    inside = sum(sizes[p] for p in seen)
    outside = [(names.get(p, '?%016x' % p), sizes[p]) for p in sizes if p not in seen]
    outside.sort(key=lambda x: -x[1])
    if a.out:
        common.write_text(a.out, '# closure of %d roots (%s edges)\n' % (len(roots), dict(kinds)) +
                          '\n'.join(sorted(names.get(p, '?%016x' % p) for p in seen)) + '\n')
    if unknown:
        print('WARNING: closure unknown for these containers (their imports could not be read): ' + '; '.join(unknown))
    L = ['# Closure of %d roots' % len(roots), '',
         ('- **Closure unknown** for: %s. Their packages show as outside without being so; do not cut from this list.'
          % '; '.join(unknown)) if unknown else '- Every container header was read.',
         '- Graph: %d packages, edges %s (hard = container header imports).' % (len(sizes), dict(kinds)),
         '- Roots: %d given, %d map cells and external actors of the root maps, %d named in config (--ini).' % (
             len(root_names), len(extra), len(cfg)),
         '- Closure: %d packages, %s MB stored; outside: %d packages, %s MB.' % (
             len(seen), common.mb(inside), len(outside), common.mb(sum(s for _, s in outside)))]
    if missing:
        L.append('- Roots not in the stage: ' + ', '.join(missing[:20]))
    L += ['', '## Cooked but outside the closure (largest 50)', '']
    L += common.md_table(['MB', 'Package'], [(common.mb(s), n) for n, s in outside[:50]], 'rl')
    md = '\n'.join(L) + '\n'
    if a.md:
        common.write_text(a.md, md)
    print(md)
    return 0


def why(a):
    paks = find_paks(a.stage)
    names, sizes, edges, by_name, _ = load_graph(paks, a.deps)
    target = by_name.get(a.package.lower())
    if target is None:
        raise SystemExit('not in the stage: ' + a.package)
    if a.roots:
        roots, _ = read_roots(a.roots, by_name)
    else:
        imported = {d for v in edges.values() for d in v}
        roots = [p for p in sizes if p not in imported]
    prev = {r: None for r in roots}
    q = collections.deque(roots)
    while q:
        p = q.popleft()
        if p == target:
            break
        for d in edges.get(p, ()):
            if d not in prev:
                prev[d] = p
                q.append(d)
    if target not in prev:
        print('%s: not reachable from the roots by the edges known (soft reference, or a root itself)' % a.package)
        return 1
    chain = []
    p = target
    while p is not None:
        chain.append(names.get(p, '?%016x' % p))
        p = prev[p]
    print(' <- '.join(chain))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    c = sub.add_parser('closure')
    c.add_argument('stage')
    c.add_argument('--roots', required=True)
    c.add_argument('--deps')
    c.add_argument('--ini', nargs='*', help='Config folders whose .ini files name packages the game loads by name '
                                           '(the engine and project Config folders)')
    c.add_argument('--out')
    c.add_argument('--md')
    w = sub.add_parser('why')
    w.add_argument('stage')
    w.add_argument('package')
    w.add_argument('--roots')
    w.add_argument('--deps')
    a = ap.parse_args()
    return closure(a) if a.cmd == 'closure' else why(a)


if __name__ == '__main__':
    sys.exit(main())
