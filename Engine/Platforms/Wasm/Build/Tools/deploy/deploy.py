#!/usr/bin/env python3
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Plan a deploy of a Wasm stage to a static host. PLAN ONLY: this tool never uploads, never reads credentials
and never calls a host's API. It writes what a deploy would do, so a person (or a later, reviewed upload step run with the
owner's explicit OK) can carry it out:

  1. the release scan (release_scan.py) of the stage; any finding blocks the plan (exit 1)
  2. the objects: every public file under <prefix>/ with its content type, cache rule and, for hosts that serve them, the
     .br objects for whole-file GETs; debug files (symbols, UAT manifests, build stamps) never go up
  3. the host's limits (bytes per file, file count) checked, and every file below the stage's root named by its lists
     (check_stage.unlisted_files): a file of another build left in the folder (an earlier configuration's Game.js/.wasm,
     a removed chunk's paks, an older archive's files) blocks the plan
  4. the switch (point the site at <prefix>: atomic for visitors), the rollback (point it back at the previous prefix) and the
     cleanup (prefixes older than the ones kept)
  5. the host configuration snippet (templates/), copied next to the plan

    python deploy.py --stage <stage>/Wasm --host static|pages|r2worker|s3cf|netlify|zip --prefix <id>
                     [--previous <id> ...] [--keep 1] --out <folder>
    python deploy.py --self-test

Exit codes: 0 plan written, 1 blocked (a non-Shipping stage, scan findings or host limits), 2 usage. Stdlib only.
"""
import argparse
import fnmatch
import glob
import json
import os
import re
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import release_scan  # noqa: E402
import check_stage  # noqa: E402

PAGE_FILES = ('index.html', 'sw.js', 'wasm-manifest.json', 'wasm-cache.json')
TYPES = {'.wasm': 'application/wasm', '.js': 'text/javascript', '.mjs': 'text/javascript', '.json': 'application/json',
         '.webmanifest': 'application/manifest+json',
         '.html': 'text/html; charset=utf-8', '.css': 'text/css', '.png': 'image/png', '.jpg': 'image/jpeg',
         '.webp': 'image/webp', '.svg': 'image/svg+xml', '.txt': 'text/plain; charset=utf-8', '.ini': 'text/plain; charset=utf-8'}
# Versioning is sw.js's job (Cache Storage keyed by each file's sha1 in wasm-cache.json), so every URL revalidates
CACHE_RULE = 'no-cache'


def type_of(name):
    return TYPES.get(os.path.splitext(name)[1].lower(), 'application/octet-stream')


def stage_configs(stage):
    """The configurations of the stage's game binaries, from UE's names: <Game>.wasm is Development, <Game>-Wasm-<Config>.wasm
    any other configuration (webrun.py config_of)."""
    matches = [re.search(r'-Wasm-(\w+)\.wasm$', p) for p in glob.glob(os.path.join(glob.escape(stage), '*', 'Binaries', 'Wasm', '*.wasm'))]
    return sorted({m.group(1) if m else 'Development' for m in matches})


def load_hosts():
    with open(os.path.join(HERE, 'hosts.json'), encoding='utf-8') as f:
        return json.load(f)


def plan(stage, host_name, prefix, previous=(), keep=1, deny_hosts=()):
    hosts = load_hosts()
    if host_name not in hosts['hosts']:
        raise SystemExit(f"unknown host '{host_name}': one of {', '.join(hosts['hosts'])}")
    host = hosts['hosts'][host_name]
    problems, objects, skipped = [], [], []
    scan = release_scan.scan(stage, deny_hosts=list(deny_hosts))
    for f in scan['findings']:
        # a file the plan leaves out (below) never goes public: its finding does not block
        if f['file'] and any(fnmatch.fnmatch(os.path.basename(f['file']), p) for p in hosts['exclude']):
            continue
        problems.append(f"release scan: {f['kind']}: {f['file']}")
    for name in PAGE_FILES:
        if not os.path.isfile(os.path.join(stage, name)):
            problems.append(f'the stage has no {name}')
    excluded = lambda rel: any(fnmatch.fnmatch(rel.rsplit('/', 1)[-1], p) for p in hosts['exclude'])
    unlisted, list_problems = check_stage.unlisted_files(stage, skip=excluded)
    problems += [f'file lists: {p}' for p in list_problems]
    problems += [f'{rel} is not in wasm-manifest.json or wasm-cache.json: a file of another build (re-stage or re-archive '
                 'into an empty folder, or delete it)' for rel in unlisted or []]
    for root, _dirs, names in os.walk(stage):
        for name in sorted(names):
            path = os.path.join(root, name)
            rel = os.path.relpath(path, stage).replace('\\', '/')
            size = os.path.getsize(path)
            if any(fnmatch.fnmatch(name, p) for p in hosts['exclude']):
                skipped.append({'file': rel, 'why': 'debug or build file'})
                continue
            if check_stage.BOOKKEEPING.search(rel):
                skipped.append({'file': rel, 'why': "staging's own record (not in the lists, read by nothing at run time)"})
                continue
            if rel == '_headers' and host['config'] != ['_headers']:
                skipped.append({'file': rel, 'why': 'host configuration comes from templates/'})
                continue
            if rel.endswith('.br'):
                raw = path[:-3]
                if not host['br_objects']:
                    skipped.append({'file': rel, 'why': 'this host does not serve .br objects'})
                    continue
                if not os.path.isfile(raw):
                    problems.append(f'{rel} has no file beside it (re-package)')
                    continue
                if os.path.getmtime(path) < os.path.getmtime(raw):
                    problems.append(f'{rel} is older than its file (re-package)')
                objects.append({'key': f'{prefix}/{rel}', 'size': size, 'type': type_of(rel[:-3]), 'encoding': 'br',
                                'cache': CACHE_RULE + ', no-transform'})
                continue
            objects.append({'key': f'{prefix}/{rel}', 'size': size, 'type': type_of(rel), 'cache': CACHE_RULE})
            if host['max_file'] and size > host['max_file']:
                problems.append(f"{rel}: {size} bytes, over the host's {host['max_file']} per file")
    if host['max_files'] and len(objects) > host['max_files']:
        problems.append(f"{len(objects)} files, over the host's {host['max_files']}")
    kept = list(previous)[-keep:] if keep else []
    deletes = [p for p in previous if p not in kept]
    if host['deploy'] == 'prefix':
        switch = f'point the site at prefix {prefix}/ (worker.js DEPLOY variable, CloudFront origin path, or the server root)'
        rollback = f'point it back at {kept[-1]}/' if kept else 'no earlier prefix kept: a rollback re-deploys the previous stage'
    else:
        switch = 'publish the objects as one deploy (the host swaps deploys atomically)'
        rollback = "promote the previous deploy in the host's dashboard or CLI"
    return {
        'version': 1, 'mode': 'plan only (nothing is uploaded by this tool)', 'stage': os.path.abspath(stage), 'host': host_name,
        'host_note': host['note'], 'prefix': prefix, 'ranges': host['ranges'],
        'objects': objects, 'bytes': sum(o['size'] for o in objects), 'skipped': skipped,
        'switch': switch, 'rollback': rollback, 'delete_prefixes': deletes, 'keep_prefixes': kept,
        'config': host['config'], 'scan': {'findings': len(scan['findings']), 'warnings': len(scan['warnings'])},
        'problems': problems, 'blocked': bool(problems),
        'notes': ([] if host['ranges'] else ['this host answers Range with 200: visitors need the service worker (do not pass ?sw=0)'])
                 + [w['kind'] for w in scan['warnings']],
    }


def write(result, out):
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, 'deploy-plan.json'), 'w', encoding='utf-8', newline='\n') as f:
        json.dump(result, f, indent=1)
    for name in result['config']:
        shutil.copyfile(os.path.join(HERE, 'templates', name) if name != 'worker.js' else os.path.join(HERE, 'worker.js'),
                        os.path.join(out, name))
    lines = [f"deploy plan ({result['mode']}): {result['host']} <- {result['stage']}",
             f"  {len(result['objects'])} objects, {result['bytes'] / 1e6:.1f} MB under {result['prefix']}/; {len(result['skipped'])} files left out",
             f"  switch: {result['switch']}", f"  rollback: {result['rollback']}",
             f"  delete later: {', '.join(result['delete_prefixes']) or 'nothing'}",
             f"  host config: {', '.join(result['config']) or 'none'} (copied to {out})"]
    lines += [f'  note: {n}' for n in result['notes']]
    lines += [f'  BLOCKED: {p}' for p in result['problems']]
    text = '\n'.join(lines)
    with open(os.path.join(out, 'deploy-plan.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write(text + '\n')
    return text


def self_test():
    ok = True

    def check(c, what):
        nonlocal ok
        ok &= bool(c)
        print(('pass ' if c else 'FAIL ') + what)

    with tempfile.TemporaryDirectory() as d:
        stage = os.path.join(d, 'Wasm')
        os.makedirs(os.path.join(stage, 'Game', 'Binaries', 'Wasm'))
        for n in PAGE_FILES + ('NOTICES.txt', 'wasm-loader.js', '_headers'):
            open(os.path.join(stage, n), 'w').write('x')
        open(os.path.join(stage, 'index.html'), 'w').write('<script src="wasm-loader.js"></script>')   # a root script counts once the page loads it
        wasm = os.path.join(stage, 'Game', 'Binaries', 'Wasm', 'Game.wasm')
        open(wasm, 'wb').write(b'\x00asm' + b'\x00' * 2000)
        open(wasm + '.br', 'wb').write(b'br')
        lists = lambda urls: json.dump([{'url': u, 'size': 1, 'sha1': '0' * 40} for u in urls], open(os.path.join(stage, 'wasm-cache.json'), 'w'))
        lists(['Game/Binaries/Wasm/Game.wasm'])
        json.dump([], open(os.path.join(stage, 'wasm-manifest.json'), 'w'))
        open(os.path.join(stage, 'Manifest_UFSFiles_Wasm.txt'), 'w').write('x')
        for host in load_hosts()['hosts']:
            r = plan(stage, host, 'v2', previous=['v0', 'v1'], keep=1)
            keys = [o['key'] for o in r['objects']]
            check(not r['blocked'], f'{host}: a clean stage plans without problems {r["problems"]}')
            check('v2/Manifest_UFSFiles_Wasm.txt' not in keys, f'{host}: UAT manifests never go up')
            check(('v2/Game/Binaries/Wasm/Game.wasm.br' in keys) == load_hosts()['hosts'][host]['br_objects'], f'{host}: .br objects only where the host serves them')
            check(r['delete_prefixes'] == ['v0'] and r['keep_prefixes'] == ['v1'], f'{host}: keeps v1, deletes v0')
            out = os.path.join(d, 'plan-' + host)
            write(r, out)
            check(all(os.path.isfile(os.path.join(out, c)) for c in r['config']), f'{host}: config snippet copied')
        stale = os.path.join(stage, 'Game', 'Content', 'Paks', 'pakchunk9-Wasm.pak')
        os.makedirs(os.path.dirname(stale))
        open(stale, 'wb').write(b'old')
        open(stale + '.br', 'wb').write(b'o')
        r = plan(stage, 'static', 'v3')
        check(r['blocked'] and any('pakchunk9-Wasm.pak is not in' in p for p in r['problems'])
              and any('pakchunk9-Wasm.pak.br is not in' in p for p in r['problems']), 'a file the lists do not name (and its .br) blocks the plan')
        os.remove(stale)
        os.remove(stale + '.br')
        partial = os.path.join(stage, 'Game', 'Content', 'Paks', 'partial.tmp')
        open(partial, 'wb').write(b'p')
        root_extra = os.path.join(stage, 'old-loader.js')
        open(root_extra, 'w').write('x')
        record = os.path.join(stage, 'Game', 'Content', 'Paks', 'WasmPakLayout.json')
        open(record, 'w').write('{}')
        r = plan(stage, 'static', 'v3')
        keys = [o['key'] for o in r['objects']]
        check('v3/Game/Content/Paks/partial.tmp' not in keys, 'an unfinished .tmp never goes up (hosts.json excludes it for every host)')
        check(any(p.startswith('old-loader.js is not in') for p in r['problems']), 'a root file the page does not name blocks the plan')
        check('v3/Game/Content/Paks/WasmPakLayout.json' not in keys and not any('WasmPakLayout' in p for p in r['problems']),
              "staging's layout record is left out of the plan, and does not block it")
        for p in (partial, root_extra, record):
            os.remove(p)
        lists_bad = [{'url': 'Game/Binaries/Wasm/Game.wasm', 'size': 1, 'sha1': '0' * 40, 'parts': 1}]
        json.dump(lists_bad, open(os.path.join(stage, 'wasm-cache.json'), 'w'))
        r = plan(stage, 'static', 'v3')
        check(r['blocked'] and any('"parts" is not a list' in p for p in r['problems']), 'an entry whose "parts" is not a list blocks the plan')
        open(os.path.join(stage, 'wasm-cache.json'), 'w').write('{"sw": "off"}')
        r = plan(stage, 'static', 'v3')
        check(r['blocked'] and any('not a list' in p for p in r['problems']), 'a stage whose list is not a list (the kill switch) blocks the plan')
        lists(['Game/Binaries/Wasm/Game.wasm', 'Game/Binaries/Wasm/Game.js'])
        open(os.path.join(stage, 'Game', 'Binaries', 'Wasm', 'Game.js'), 'w').write('k="AKIA' + 'ABCDEFGHIJKLMNOP"')
        r = plan(stage, 'static', 'v3')
        check(r['blocked'] and any('AWS' in p for p in r['problems']), 'a planted key blocks the plan')
        os.remove(os.path.join(stage, 'Game', 'Binaries', 'Wasm', 'Game.js'))
        open(os.path.join(stage, 'big.ucas'), 'wb').write(b'\x00' * (26214400 + 1))
        r = plan(stage, 'pages', 'v4')
        check(r['blocked'] and any('per file' in p for p in r['problems']), "a file over Pages' 25 MiB blocks a pages plan")
        lists(['Game/Binaries/Wasm/Game.wasm'])
        check(stage_configs(stage) == ['Development'], 'Game.wasm is a Development stage')
        os.rename(wasm, os.path.join(os.path.dirname(wasm), 'Game-Wasm-Shipping.wasm'))
        check(stage_configs(stage) == ['Shipping'], 'Game-Wasm-Shipping.wasm is a Shipping stage')
    print('all passed' if ok else 'FAILED')
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--stage')
    ap.add_argument('--host')
    ap.add_argument('--prefix', help='the new deploy id, e.g. the engine and game commits')
    ap.add_argument('--previous', nargs='*', default=[], help='earlier prefixes, oldest first')
    ap.add_argument('--keep', type=int, default=1, help='earlier prefixes kept for tabs still open on them')
    ap.add_argument('--out', help='folder for deploy-plan.json, deploy-plan.txt and the host configuration')
    ap.add_argument('--allow-non-shipping', action='store_true',
                    help='plan a Development, Debug or Test stage anyway: internal testing only, never a public host')
    ap.add_argument('--deny-host', action='append', default=[], help='extra host or machine name the scan must not find')
    ap.add_argument('--upload', action='store_true', help=argparse.SUPPRESS)
    ap.add_argument('--self-test', action='store_true')
    a = ap.parse_args()
    if a.self_test:
        return self_test()
    if a.upload:
        print('deploy.py plans only: it never uploads. Publishing is a public action; carry out the plan yourself, or use a '
              'reviewed upload step with the owner\'s explicit OK.')
        return 2
    if not (a.stage and a.host and a.prefix and a.out) or not os.path.isdir(a.stage):
        ap.print_usage()
        return 2
    other = [c for c in stage_configs(a.stage) if c != 'Shipping']
    if other and not a.allow_non_shipping:
        # an older plan left in --out must not look like this stage's
        for name in ('deploy-plan.json', 'deploy-plan.txt'):
            if os.path.isfile(os.path.join(a.out, name)):
                os.remove(os.path.join(a.out, name))
        print(f"BLOCKED: the stage is a {' and '.join(other)} build, not Shipping: package with -clientconfig=Shipping to deploy "
              "(for an internal host only: --allow-non-shipping, UAT -WasmDeployAllowNonShipping)")
        return 1
    r = plan(a.stage, a.host, a.prefix, a.previous, a.keep,
             deny_hosts=sorted(release_scan.default_hosts()) + a.deny_host)
    if other:
        r['notes'].append(f"a {' and '.join(other)} stage, planned with --allow-non-shipping: it keeps source paths and accepts "
                          "?args= from a link, so deploy it only to an internal host")
    print(write(r, a.out))
    return 1 if r['blocked'] else 0


if __name__ == '__main__':
    sys.exit(main())
