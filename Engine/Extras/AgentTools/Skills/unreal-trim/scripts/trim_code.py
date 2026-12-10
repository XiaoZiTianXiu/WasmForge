"""Code size attribution for a wasm (Wasm) or a Windows exe/dll: bytes by module, plugin and section.

  trim_code.py relink --rsp <Target>.js.rsp --out <dir> [--emcc <emcc>] [--dry-run]
      Re-runs a wasm link from UBT's response file into <dir> with a linker map (-Wl,-Map) and a symbol map
      (--emit-symbol-map); the original output is not touched. Use it when the link you measure wrote no map
      (Development links write none). Run it with the same emscripten the build used.
  trim_code.py wasm <file.wasm> --map <file.wasm-ld.map> [--symbols <file.js.symbols>] [--roots <dir> ...]
                    [--json <out.json>] [--md <out.md>] [--top 40] [--brotli]
      Attributes the code section (function bodies) and the data section (segments) of the wasm to link inputs from
      the wasm-ld map, then to modules (UBT object folders) and plugins (nearest .uplugin above the module's
      .Build.cs under --roots, default: the engine this script lives in). Sizes are the final wasm's: each input's
      share of the map's CODE (DATA) bytes is scaled to the final section, which differs from the map's by the
      post-link optimisations. --brotli adds per-module Brotli estimates (concatenated bodies; scaled so the sum
      equals the whole code section's Brotli size).
  trim_code.py exe <file.map> [--roots ...] [--json ...] [--md ...]
      Attributes an MSVC/lld-link map file (`bCreateMapFile = true`) by section contribution to modules and plugins.
  trim_code.py compare <old.json> <new.json> [--md <out.md>]
      Deltas by module and plugin between two reports.

The report also checks the browser's function limit (1,000,000 functions in a module, Chrome and Firefox) and lists
generated-code kinds by name when a symbol map is given (UHT exec thunks `exec*`, static-initialisation and
destructor stubs, Z_Construct registration functions).
"""
import argparse
import collections
import os
import re
import shlex
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from trimlib import common, wasm as W  # noqa: E402
from trimlib.modules import ModuleIndex, module_of_input  # noqa: E402

FUNCTION_LIMIT = 1000000


# ---------------------------------------------------------------------------------------------------------------- relink

def rsp_tokens(path):
    text = open(path, encoding='utf-8-sig', errors='replace').read()
    return shlex.split(text, posix=False)


def find_emxx():
    """em++ (UBT's link driver; emcc would not link libc++): WASM_EMSDK_ROOT or EMSDK, then PATH."""
    import shutil
    for root in (os.environ.get('WASM_EMSDK_ROOT'), os.environ.get('EMSDK')):
        if root:
            for name in ('em++.exe', 'em++.bat', 'em++'):
                p = os.path.join(root, 'upstream', 'emscripten', name)
                if os.path.exists(p):
                    return p
    return shutil.which('em++') or shutil.which('em++.bat')


def relink(a):
    toks = rsp_tokens(a.rsp)
    out_dir = os.path.abspath(a.out)
    os.makedirs(out_dir, exist_ok=True)
    new, i, base = [], 0, None
    while i < len(toks):
        t = toks[i]
        if t == '-o' and i + 1 < len(toks):
            orig = toks[i + 1].strip('"')
            base = os.path.basename(orig)
            new += ['-o', '"%s"' % os.path.join(out_dir, base).replace('\\', '/')]
            i += 2
            continue
        new.append(t)
        i += 1
    if not base:
        raise SystemExit('relink: no -o in ' + a.rsp)
    stem = os.path.splitext(base)[0]
    new += ['-Wl,-Map=%s' % os.path.join(out_dir, stem + '.wasm-ld.map').replace('\\', '/'), '--emit-symbol-map']
    rsp = os.path.join(out_dir, stem + '.relink.rsp')
    with open(rsp, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(new) + '\n')
    emcc = a.emcc or find_emxx()
    if not emcc:
        raise SystemExit('relink: em++ not found: pass --emcc <emsdk>/upstream/emscripten/em++(.exe|.bat) '
                         '(the driver UBT links with)')
    cmd = [emcc, '@' + rsp]
    print('relink:', ' '.join(cmd), flush=True)
    if a.dry_run:
        return 0
    r = subprocess.run(cmd, cwd=out_dir)
    print('relink: exit', r.returncode, '->', out_dir)
    return r.returncode


# ---------------------------------------------------------------------------------------------------------------- wasm

KIND_RULES = [
    ('UHT exec thunks', re.compile(r'::exec[A-Z_]\w*\(|(^|[ :])exec[A-Z]\w*\(UObject\*, FFrame&')),
    ('UHT registration (Z_Construct/StaticRegister)', re.compile(r'Z_Construct_U|StaticRegisterNatives|Z_Construct_UClass|'
                                                                r'Z_Construct_UScriptStruct|Z_Construct_UEnum|__GetStaticClass')),
    ('static destructor stubs (the -fc++-static-destructors lever)', re.compile(r'__cxx_global_array_dtor|__dtor_|__cxa_atexit')),
    ('static initialisers', re.compile(r'__cxx_global_var_init|_GLOBAL__sub_I_')),
    ('delegates', re.compile(r'TBaseFunctorDelegateInstance|TBaseUObjectMethodDelegateInstance|TBaseRawMethodDelegateInstance|'
                             r'TBaseSPMethodDelegateInstance|TBaseUFunctionDelegateInstance|TCommonDelegateInstanceState')),
    ('TArray/TMap/TSet templates', re.compile(r'^(TArray|TSet|TMap|TSparseArray|TBitArray)<')),
]


def wasm_report(a):
    wm = W.Wasm(a.wasm)
    code = wm.section(10)
    data = wm.section(11)
    rows = W.read_link_map(a.map)
    map_sections = collections.Counter(r[0] for r in rows)
    data_subs = collections.Counter(r[1] for r in rows if r[1])
    sec_code = next((s for s in map_sections if s.upper() == 'CODE'), None)
    sec_data = next((s for s in map_sections if s.upper() == 'DATA'), None)
    by_input = collections.defaultdict(lambda: collections.Counter())
    funcs_by_input = collections.Counter()
    map_code = map_data = 0
    for sec, subsec, inp, chunk, size in rows:
        if subsec in ('.bss', '.tbss'):
            continue  # zero-initialised: not in the file
        if sec == sec_code:
            by_input[inp]['code'] += size
            funcs_by_input[inp] += 1
            map_code += size
        elif sec == sec_data:
            by_input[inp]['data'] += size
            map_data += size
        else:
            by_input[inp]['other:' + sec] += size
    code_scale = code[3] / map_code if map_code else 0
    data_scale = data[3] / map_data if (data and map_data) else 0
    roots = a.roots or [common.engine_dir()]
    index = ModuleIndex([r for r in roots if r]) if not a.no_index else None
    mods = collections.defaultdict(lambda: {'code': 0.0, 'data': 0.0, 'functions': 0, 'inputs': 0, 'kind': '',
                                            'owner': '', 'owner_kind': ''})
    for inp, c in by_input.items():
        mod, kind = module_of_input(inp)
        m = mods[mod]
        m['code'] += c['code'] * code_scale
        m['data'] += c['data'] * data_scale
        m['functions'] += funcs_by_input[inp]
        m['inputs'] += 1
        m['kind'] = kind
        if not m['owner']:
            if kind == 'ubt' and index:
                info = index.lookup(mod)
                if info:
                    m['owner'], m['owner_kind'] = info['owner'], info['kind']
                    m['name'] = info['name']
                else:
                    m['owner'], m['owner_kind'] = '?', 'unknown'
            elif kind == 'thirdparty':
                m['owner'], m['owner_kind'] = 'ThirdParty', 'thirdparty'
            else:
                m['owner'], m['owner_kind'] = kind, kind
    plugins = collections.defaultdict(lambda: {'code': 0.0, 'data': 0.0, 'modules': 0, 'kind': ''})
    for name, m in mods.items():
        p = plugins[m['owner']]
        p['code'] += m['code']
        p['data'] += m['data']
        p['modules'] += 1
        p['kind'] = m['owner_kind']
    n_funcs = wm.imported_functions + len(wm.bodies)
    rep = common.meta('trim_code.py wasm', wasm=os.path.abspath(a.wasm), map=os.path.abspath(a.map),
                      wasm_bytes=len(wm.data), commit=common.git_commit(a.wasm))
    rep['sections'] = [{'id': s[0], 'name': s[1], 'bytes': s[3]} for s in wm.sections]
    rep['functions'] = {'defined': len(wm.bodies), 'imported': wm.imported_functions, 'total': n_funcs,
                        'browser_limit': FUNCTION_LIMIT, 'within_limit': n_funcs <= FUNCTION_LIMIT,
                        'map_code_chunks': sum(funcs_by_input.values())}
    rep['map'] = {'code_bytes': map_code, 'data_bytes': map_data, 'code_scale': round(code_scale, 4),
                  'data_scale': round(data_scale, 4), 'sections': dict(map_sections), 'data_segments': dict(data_subs)}
    rep['totals'] = {'code': code[3] if code else 0, 'data': data[3] if data else 0, 'file': len(wm.data)}
    if a.brotli and common.have_brotli():
        rep['brotli'] = brotli_split(wm, rows, sec_code, a, W.read_symbol_map(a.symbols) if a.symbols else None)
    if a.symbols:
        rep['kinds'] = kinds_from_symbols(wm, W.read_symbol_map(a.symbols))
    rep['modules'] = sorted(({'module': m.get('name', k), **{x: (round(v) if isinstance(v, float) else v)
                                                             for x, v in m.items() if x != 'name'}}
                             for k, m in mods.items()), key=lambda r: -(r['code'] + r['data']))
    rep['plugins'] = sorted(({'owner': k, **{x: (round(v) if isinstance(v, float) else v) for x, v in p.items()}}
                             for k, p in plugins.items()), key=lambda r: -(r['code'] + r['data']))
    if a.json:
        common.write_json(a.json, rep)
    md = wasm_md(rep, a.top)
    if a.md:
        common.write_text(a.md, md)
    print(md if not a.md else md.split('\n## Modules')[0])
    return 0


def brotli_split(wm, rows, sec_code, a, names=None):
    """Per-module Brotli of the concatenated function bodies, scaled to the whole code section's Brotli. Bodies are
    paired with map chunks by function name (symbol map) or, without one, by position when the counts agree."""
    code = wm.section(10)
    whole = common.brotli_len(wm.data[code[2]:code[2] + code[3]])
    chunks = [(inp, chunk) for sec, sub, inp, chunk, size in rows if sec == sec_code]
    owner_of_body = {}
    if len(chunks) == len(wm.bodies):  # the map lists CODE chunks in output order
        for (inp, _), (idx, _) in zip(chunks, wm.bodies):
            owner_of_body[idx] = module_of_input(inp)[0]
    elif names:
        by_name = {}
        for inp, chunk in chunks:
            by_name.setdefault(chunk, inp)
        for idx, _ in wm.bodies:
            n = names.get(idx)
            if n in by_name:
                owner_of_body[idx] = module_of_input(by_name[n])[0]
    else:
        return {'whole_code': whole, 'note': 'map chunks (%d) != wasm bodies (%d) and no symbol map: per-module '
                'Brotli skipped' % (len(chunks), len(wm.bodies))}
    parts = collections.defaultdict(list)
    b = wm.data
    _, pos = W.leb(b, code[2])
    for idx, ln in wm.bodies:
        parts[owner_of_body.get(idx, '(unmatched)')].append(b[pos:pos + ln])
        pos += ln
    raw = {m: common.brotli_len(b''.join(v), quality=a.brotli_quality) for m, v in parts.items()}
    tot = sum(raw.values()) or 1
    return {'whole_code': whole, 'quality_per_module': a.brotli_quality,
            'matched_bodies': len(owner_of_body), 'bodies': len(wm.bodies),
            'modules': {m: round(v * whole / tot) for m, v in sorted(raw.items(), key=lambda x: -x[1])}}


def kinds_from_symbols(wm, names):
    sizes = dict(wm.bodies)
    out = collections.Counter()
    cnt = collections.Counter()
    for i, n in names.items():
        if i not in sizes:
            continue
        for kind, rx in KIND_RULES:
            if rx.search(n):
                out[kind] += sizes[i]
                cnt[kind] += 1
                break
    return {k: {'bytes': out[k], 'functions': cnt[k]} for k in out}


def wasm_md(rep, top):
    t = rep['totals']
    f = rep['functions']
    L = ['# Code size: %s' % os.path.basename(rep['wasm']), '',
         '- Measured %s on %s; commit of the wasm\'s checkout: %s. %s.' % (rep['utc'], rep['machine'], rep['commit'],
                                                                         rep['units']),
         '- File %s MB: code %s MB, data %s MB, other %s MB.' % (
             common.mb(t['file']), common.mb(t['code']), common.mb(t['data']),
             common.mb(t['file'] - t['code'] - t['data'])),
         '- Functions: %d defined + %d imported = %d (browser limit %d: %s).' % (
             f['defined'], f['imported'], f['total'], f['browser_limit'], 'ok' if f['within_limit'] else 'OVER'),
         '- Map scale (final / map bytes): code %.4f, data %.4f.' % (rep['map']['code_scale'], rep['map']['data_scale'])]
    if 'brotli' in rep:
        L.append('- Code section Brotli (q11, 24-bit window): %s MB.' % common.mb(rep['brotli']['whole_code']))
    L += ['', '## Owners (plugin, engine folder, third party, toolchain)', '']
    L += common.md_table(['Owner', 'Kind', 'Modules', 'Code MB', 'Data MB'],
                         [(p['owner'], p['kind'], p['modules'], common.mb(p['code']), common.mb(p['data']))
                          for p in rep['plugins'][:top]], 'llrrr')
    L += ['', '## Modules (top %d by code + data)' % top, '']
    br = rep.get('brotli', {}).get('modules', {})
    L += common.md_table(['Module', 'Owner', 'Functions', 'Code MB', 'Data MB', 'Code Brotli MB'],
                         [(m['module'], m['owner'], m['functions'], common.mb(m['code']), common.mb(m['data']),
                           common.mb(br[m['module']]) if m['module'] in br else '')
                          for m in rep['modules'][:top]], 'llrrrr')
    if rep.get('kinds'):
        L += ['', '## Generated-code kinds (by symbol name)', '']
        L += common.md_table(['Kind', 'Functions', 'MB'],
                             [(k, v['functions'], common.mb(v['bytes'])) for k, v in
                              sorted(rep['kinds'].items(), key=lambda x: -x[1]['bytes'])], 'lrr')
    return '\n'.join(L) + '\n'


# ---------------------------------------------------------------------------------------------------------------- exe

def exe_report(a):
    """MSVC/lld-link map: ' 0001:00000000 00012345H .text$mn  CODE' section table, then
    ' 0001:00000010       ?Func@@...  0000000140001010 f   Module.obj' public symbols. Contributions are taken
    from the symbol lines (address deltas within a section), charged to the object's module folder."""
    syms = []
    sects = {}
    rx_sec = re.compile(r'^\s*([0-9a-fA-F]{4}):([0-9a-fA-F]{8})\s+([0-9a-fA-F]{8})H\s+(\S+)\s+(\S+)')
    rx_sym = re.compile(r'^\s*([0-9a-fA-F]{4}):([0-9a-fA-F]{8})\s+(\S+)\s+([0-9a-fA-F]{8,16})\s+(?:f\s+)?(?:i\s+)?(\S+)\s*$')
    with open(a.map, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = rx_sec.match(line)
            if m and not line.strip().startswith('Address'):
                seg = int(m.group(1), 16)
                sects.setdefault(seg, []).append((int(m.group(2), 16), int(m.group(3), 16), m.group(4), m.group(5)))
                continue
            m = rx_sym.match(line)
            if m:
                syms.append((int(m.group(1), 16), int(m.group(2), 16), m.group(5)))
    syms.sort()
    seg_end = {s: max(o + n for o, n, _, _ in v) for s, v in sects.items()}
    seg_class = {}
    for s, v in sects.items():
        seg_class[s] = collections.Counter(c for _, _, _, c in v).most_common(1)[0][0]
    roots = a.roots or [common.engine_dir()]
    index = ModuleIndex([r for r in roots if r])
    mods = collections.defaultdict(collections.Counter)
    for i, (seg, off, obj) in enumerate(syms):
        nxt = syms[i + 1] if i + 1 < len(syms) and syms[i + 1][0] == seg else None
        size = (nxt[1] if nxt else seg_end.get(seg, off)) - off
        lib, _, member = obj.partition(':')  # "Lib.lib:Member.obj" for archive members
        mod = member or lib
        mod = re.sub(r'(?i)\.(obj|o)$', '', mod)
        mod = re.sub(r'(?i)\.cpp$', '', mod)
        m = re.match(r'(?i)^Module\.([^.]+)(?:\.gen)?(?:\.\d+)?$', mod)
        if m:
            mod = m.group(1)
        elif member:
            mod = re.sub(r'(?i)^(UnrealEditor-|UnrealGame-)?(.+?)(\.lib)?$', r'\2', lib)
        elif index.lookup(mod) is None and '.' in mod:
            mod = mod.split('.')[0]  # <File>.gen / <File>.cpp outside unity: the module index decides below
        mods[mod][seg_class.get(seg, str(seg))] += max(size, 0)
    owners = collections.defaultdict(collections.Counter)
    for mod, c in mods.items():
        info = index.lookup(mod)
        owner = info['owner'] if info else '?'
        owners[owner].update(c)
    rep = common.meta('trim_code.py exe', map=os.path.abspath(a.map))
    rep['modules'] = sorted(({'module': k, **v, 'total': sum(v.values())} for k, v in mods.items()),
                            key=lambda r: -r['total'])
    rep['plugins'] = sorted(({'owner': k, **v, 'total': sum(v.values())} for k, v in owners.items()),
                            key=lambda r: -r['total'])
    if a.json:
        common.write_json(a.json, rep)
    L = ['# Code size: %s' % os.path.basename(a.map), '']
    L += common.md_table(['Owner', 'MB'], [(p['owner'], common.mb(p['total'])) for p in rep['plugins'][:a.top]], 'lr')
    L += ['']
    L += common.md_table(['Module', 'MB'], [(m['module'], common.mb(m['total'])) for m in rep['modules'][:a.top]], 'lr')
    md = '\n'.join(L) + '\n'
    if a.md:
        common.write_text(a.md, md)
    print(md)
    return 0


# ---------------------------------------------------------------------------------------------------------------- compare

def compare(a):
    import json
    old = json.load(open(a.old, encoding='utf-8'))
    new = json.load(open(a.new, encoding='utf-8'))
    L = ['# Code size compare', '', '- old: `%s`' % old.get('wasm', old.get('map')), '- new: `%s`' % new.get('wasm', new.get('map')), '']
    if 'totals' in old and 'totals' in new:
        L += common.md_table(['Total', 'Old MB', 'New MB', 'Delta MB'],
                             [(k, common.mb(old['totals'][k]), common.mb(new['totals'][k]),
                               common.mb(new['totals'][k] - old['totals'][k])) for k in new['totals']], 'lrrr')
        L.append('')
    for key, label in (('plugins', 'owner'), ('modules', 'module')):
        o = {r[label]: r.get('code', 0) + r.get('data', 0) + r.get('total', 0) for r in old[key]}
        n = {r[label]: r.get('code', 0) + r.get('data', 0) + r.get('total', 0) for r in new[key]}
        d = sorted(((k, o.get(k, 0), n.get(k, 0)) for k in set(o) | set(n)), key=lambda x: (x[2] - x[1]))
        L += ['## %s (largest changes)' % key.capitalize(), '']
        L += common.md_table([label.capitalize(), 'Old MB', 'New MB', 'Delta MB'],
                             [(k, common.mb(x), common.mb(y), common.mb(y - x)) for k, x, y in d if x != y][:a.top], 'lrrr')
        L.append('')
    md = '\n'.join(L) + '\n'
    if a.md:
        common.write_text(a.md, md)
    print(md)
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    r = sub.add_parser('relink')
    r.add_argument('--rsp', required=True)
    r.add_argument('--out', required=True)
    r.add_argument('--emcc')
    r.add_argument('--dry-run', action='store_true')
    w = sub.add_parser('wasm')
    w.add_argument('wasm')
    w.add_argument('--map', required=True)
    w.add_argument('--symbols')
    w.add_argument('--roots', nargs='*')
    w.add_argument('--no-index', action='store_true', help='skip the Build.cs walk (no plugin owners)')
    w.add_argument('--json')
    w.add_argument('--md')
    w.add_argument('--top', type=int, default=40)
    w.add_argument('--brotli', action='store_true')
    w.add_argument('--brotli-quality', type=int, default=9, help='quality of the per-module estimate (default 9)')
    e = sub.add_parser('exe')
    e.add_argument('map')
    e.add_argument('--roots', nargs='*')
    e.add_argument('--json')
    e.add_argument('--md')
    e.add_argument('--top', type=int, default=40)
    c = sub.add_parser('compare')
    c.add_argument('old')
    c.add_argument('new')
    c.add_argument('--md')
    c.add_argument('--top', type=int, default=40)
    a = ap.parse_args()
    return {'relink': relink, 'wasm': wasm_report, 'exe': exe_report, 'compare': compare}[a.cmd](a)


if __name__ == '__main__':
    sys.exit(main())
