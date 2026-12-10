"""Size report of a staged build on the player's yardsticks, plus the trim ledger.

  trim_report.py stage <staged platform dir> [--name <n>] [--json <out.json>] [--md <out.md>] [--top 50]
                 [--compare <old report .json | stage dir>] [--no-classes] [--paklists <dir>] [--epic]
                 [--compute-brotli]
  trim_report.py ledger add <report.json> --ledger <ledger.json> --step <n> --note "<one lever>" [--keep|--revert]
  trim_report.py ledger render --ledger <ledger.json> [--md <ledger.md>]

Measured from the stage's files only (nothing is estimated unless the report says so):
- files: stored bytes, wire bytes (web: the `.br` sibling the server sends, its Brotli window read from the stream
  header; --rebrotli shows what quality 11 / 24-bit window gives; a sibling older than its file is flagged stale; files without one are compressed at Brotli quality 11 / 24-bit window when `brotli` imports and the file is
  under 64 MB or --compute-brotli is given), and the install total;
- web: what the page fetches before play (the loader's cache list minus late entries, plus the page itself) and later;
- IoStore containers: stored bytes by chunk type (package data, shader code, headers), padding, package data by class
  (from each package's main export in its export map, script classes from global.utoc), by mount and folder, the top
  packages; optional containers apart;
- .pak files: entries grouped by kind (config, localization, ICU, fonts, Slate, plugin descriptors, asset registry, ...)
  from the pak index (unencrypted) or the staging response files (--paklists, uncompressed source sizes: estimate);
- --epic: the Epic Games Store first-install download (BuildPatchServices emulation: name-sorted files as one stream in
  1 MiB chunks, zlib level 9 kept only when it saves 10 % and 64 KiB, 98-byte chunk headers).
MB = 10^6 bytes.
"""
import argparse
import collections
import gzip
import json
import os
import re
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from trimlib import common, iostore as io, pak as pakmod  # noqa: E402

DEBUG_EXT = {'.pdb', '.map', '.objpaths', '.sym', '.debug', '.symbols', '.dwp', '.dwarf'}
PAGE_EXT = {'.html', '.js', '.json', '.css', '.wasm', '.ico', '.png', '.webmanifest', '.txt'}

# exact class name -> bucket; then ordered substrings; else 'data'
CLASS_EXACT = {
    'Texture2D': 'texture', 'TextureCube': 'texture', 'Texture2DArray': 'texture', 'TextureCubeArray': 'texture',
    'VolumeTexture': 'texture', 'TextureLightProfile': 'texture', 'LightMapTexture2D': 'texture',
    'ShadowMapTexture2D': 'texture', 'VirtualTexture2D': 'texture', 'RuntimeVirtualTexture': 'texture',
    'StaticMesh': 'staticmesh', 'SkeletalMesh': 'skeletal', 'Skeleton': 'skeletal', 'PhysicsAsset': 'skeletal',
    'GeometryCollection': 'staticmesh', 'Material': 'material', 'MaterialInstanceConstant': 'material',
    'MaterialFunction': 'material', 'MaterialParameterCollection': 'material', 'SubsurfaceProfile': 'material',
    'PhysicalMaterial': 'data', 'NiagaraSystem': 'niagara', 'NiagaraEmitter': 'niagara', 'NiagaraScript': 'niagara',
    'ParticleSystem': 'niagara', 'World': 'level', 'MapBuildDataRegistry': 'level', 'Level': 'level',
    'BlueprintGeneratedClass': 'blueprint', 'UserDefinedStruct': 'data', 'UserDefinedEnum': 'data',
    'WidgetBlueprintGeneratedClass': 'ui', 'Font': 'ui', 'FontFace': 'ui', 'SlateBrushAsset': 'ui',
    'SlateWidgetStyleAsset': 'ui', 'AnimBlueprintGeneratedClass': 'anim', 'AnimSequence': 'anim',
    'AnimMontage': 'anim', 'BlendSpace': 'anim', 'BlendSpace1D': 'anim', 'PoseAsset': 'anim', 'LevelSequence': 'anim',
    'ControlRigBlueprintGeneratedClass': 'anim', 'RigVMBlueprintGeneratedClass': 'anim', 'IKRigDefinition': 'anim',
    'IKRetargeter': 'anim', 'PoseSearchDatabase': 'anim', 'ChooserTable': 'anim',
    'SoundWave': 'sound', 'SoundCue': 'sound', 'MetaSoundSource': 'sound', 'MetaSoundPatch': 'sound',
    'SoundAttenuation': 'sound', 'SoundClass': 'sound', 'SoundSubmix': 'sound', 'SoundMix': 'sound',
    'DataTable': 'data', 'CurveTable': 'data', 'CurveFloat': 'data', 'StringTable': 'data',
    'CurveLinearColorAtlas': 'texture', 'NNEModelData': 'other', 'FileMediaSource': 'other',
}
CLASS_SUBSTR = [('Texture', 'texture'), ('MetaSound', 'sound'), ('Sound', 'sound'), ('Audio', 'sound'),
                ('Niagara', 'niagara'), ('Particle', 'niagara'), ('Material', 'material'), ('Widget', 'ui'),
                ('Anim', 'anim'), ('BlendSpace', 'anim'), ('Landscape', 'level'), ('HLOD', 'level'),
                ('StaticMesh', 'staticmesh'), ('SkeletalMesh', 'skeletal'), ('Font', 'ui'),
                ('BlueprintGeneratedClass', 'blueprint')]


def bucket(cls, name):
    if '/__ExternalActors__/' in name or '/__ExternalObjects__/' in name:
        return 'level'
    if not cls:
        return '(unparsed)'
    if cls in CLASS_EXACT:
        return CLASS_EXACT[cls]
    if cls.startswith('BP:'):
        return 'blueprint'
    for s, b in CLASS_SUBSTR:
        if s in cls:
            return b
    return 'data'


def file_kind(rel):
    parts = rel.split('/')
    low = rel.lower()
    ext = os.path.splitext(low)[1]
    if ext == '.br':
        return 'br_sibling'
    if len(parts) == 1 and (rel.startswith('Manifest_') or rel in ('NOTICES.txt',)):
        return 'stage_meta'
    if 'saved' in [x.lower() for x in parts[:2]]:
        return 'run_leftovers'
    if ext in DEBUG_EXT or low.endswith('.js.symbols'):
        return 'debug'
    if '/content/paks/' in '/' + low:
        if ext in ('.ucas', '.utoc', '.pak'):
            return 'containers'
        if ext in ('.sig', '.umeta'):
            return 'container_meta'
    if 'binaries' in [x.lower() for x in parts]:
        return 'binaries'
    if len(parts) == 1 and (ext in PAGE_EXT or rel.startswith('_')):
        return 'page'
    return 'loose'


def pak_group(path):
    low = path.lower()
    d = re.sub(r'^(\.\./)+', '', path)
    if low.endswith('assetregistry.bin'):
        return 'asset registry'
    if '/localization/' in low or low.endswith(('.locres', '.locmeta')):
        return 'localization'
    if '/internationalization/' in low:
        return 'ICU data (Internationalization)'
    if low.endswith('.ini') or '/config/' in low:
        return 'config'
    if low.endswith(('.ttf', '.otf', '.ufont')):
        return 'fonts'
    if '/slate/' in low:
        return 'Slate images'
    if low.endswith(('.uplugin', '.upluginmanifest', '.uproject')):
        return 'plugin descriptors'
    if low.endswith(('.ushaderbytecode', '.shk')) or 'shadercache' in low:
        return 'shader libraries'
    return '/'.join(d.split('/')[:3])


# ---------------------------------------------------------------------------------------------------------- scan

def find_paks(stage):
    for root, dirs, files in os.walk(stage):
        if os.path.basename(root) == 'Paks' and any(f.endswith(('.utoc', '.pak')) for f in files):
            return root
    return None


def brotli_window(path):
    """Window bits of a Brotli stream from its first bytes (RFC 7932 section 9.1), or None."""
    try:
        with open(path, 'rb') as f:
            b = f.read(2)
    except OSError:
        return None
    if not b:
        return None
    v = b[0] | ((b[1] << 8) if len(b) > 1 else 0)
    if not v & 1:
        return 16
    n = (v >> 1) & 7
    if n:
        return 17 + n
    m = (v >> 4) & 7
    if m == 1:
        return 'large'
    return 17 if m == 0 else 8 + m


def wire_size(path, size, compute, notes):
    br = path + '.br'
    if os.path.exists(br):
        if os.path.getmtime(br) + 1 < os.path.getmtime(path):
            notes.append('stale .br (older than its file): ' + path)
        return os.path.getsize(br), 'sibling (window %s)' % brotli_window(br)
    if size <= 1024:
        return size, 'raw (small)'
    if common.have_brotli() and (compute or size < 64e6):
        with open(path, 'rb') as f:
            return common.brotli_len(f.read()), 'computed q11/24'
    return None, 'unknown'


def scan(stage, classes=True, compute_brotli=False, log=print, rebrotli=False, raw_brotli=False):
    stage = os.path.abspath(stage)
    files = []
    notes = []
    for root, dirs, fs in os.walk(stage):
        for f in fs:
            p = os.path.join(root, f)
            rel = os.path.relpath(p, stage).replace(os.sep, '/')
            k = file_kind(rel)
            if k == 'br_sibling':
                if not os.path.exists(p[:-3]):
                    notes.append('orphan .br: ' + rel)
                continue
            s = os.path.getsize(p)
            w, how = (wire_size(p, s, compute_brotli, notes) if k not in ('debug', 'stage_meta', 'run_leftovers')
                      else (None, ''))
            e = {'path': rel, 'kind': k, 'bytes': s, 'wire': w, 'wire_from': how}
            if (rebrotli and w is not None and 'window 24' not in how and s > 1024 and common.have_brotli()
                    and k not in ('debug', 'stage_meta', 'run_leftovers')):
                with open(p, 'rb') as f:
                    e['wire_q11w24'] = common.brotli_len(f.read())
            files.append(e)
    paks = find_paks(stage)
    sc = {'stage': stage, 'paks': paks, 'files': files, 'notes': notes, 'containers': {}, 'packages': {},
          'shader_libs': [], 'pak_entries': {}, 'parse_fail': 0, 'classes_parsed': False}
    if not paks:
        return sc
    script = io.script_objects(paks) if classes else {}
    sc['classes_parsed'] = bool(script)
    pk = sc['packages']
    for f in sorted(os.listdir(paks)):
        full = os.path.join(paks, f)
        if f.endswith('.pak'):
            info = pakmod.read_pak(full)
            if info:
                sc['pak_entries'][f] = info
        if not f.endswith('.utoc'):
            continue
        c = f[:-5]
        t = io.Toc(full)
        opt = 'optional' in c.lower()
        ucas = sum(os.path.getsize(u) for u in t.ucas_files())
        ci = {'optional': opt, 'encrypted': t.encrypted, 'utoc': os.path.getsize(full), 'ucas': ucas,
              'pak': os.path.getsize(os.path.join(paks, c + '.pak')) if os.path.exists(os.path.join(paks, c + '.pak')) else 0,
              'entries': t.entry_count, 'by_type': collections.Counter(), 'packages': 0,
              'methods': t.methods[1:], 'block_size': t.block_size, 'toc_version': t.version}
        rd = io.Reader(t) if not t.encrypted else None
        for i in range(t.entry_count):
            ty = t.chunk_type(i)
            st = t.stored_size(i)
            ci['by_type'][ty] += st
            if ty in io.SHADER_TYPES:
                if ty == 8 and t.files and i in t.files:
                    sc['shader_libs'].append((c, t.files[i], st))
                sc.setdefault('shader_chunks', []).append((c, t.offlen[i][0], ty, t.files.get(i) if (t.files and ty == 8) else None, st))
                continue
            if ty not in io.PKG_TYPES:
                continue
            pid = t.package_id(i)
            d = pk.get(pid)
            if d is None:
                d = pk[pid] = {'name': None, 'home': None, 'cls': None, 'nonopt': 0, 'opt': 0, 'export': 0, 'bulk': 0,
                               'optbulk': 0, 'mmbulk': 0}
            fname = t.files.get(i) if t.files else None
            if fname and (ty == 1 or d['name'] is None):
                d['name'] = io.package_name(fname)
            if ty == 1:
                d['home'] = c
                ci['packages'] += 1
                if rd is not None and script:
                    short = (fname or '').rsplit('/', 1)[-1].split('.')[0]
                    try:
                        d['cls'] = io.main_export_class(rd, i, short, script)
                    except Exception:
                        sc['parse_fail'] += 1
            d[io.PKG_TYPES[ty]] += st
            d['opt' if opt else 'nonopt'] += st
        if rd:
            rd.close()
        if raw_brotli and common.have_brotli() and not t.encrypted:
            # the wire cost of storing this container uncompressed: Brotli over its decoded blocks
            rd2 = io.Reader(t)
            raw_n = [0]

            def blocks():
                for (off, csize, usize, meth) in t.blocks:
                    part = off // t.partition_size if t.partition_count > 1 else 0
                    fn = rd2.base + ('.ucas' if part == 0 else '_s%d.ucas' % part)
                    fh = rd2.fh.get(fn) or rd2.fh.setdefault(fn, open(fn, 'rb'))
                    fh.seek(off % t.partition_size if t.partition_count > 1 else off)
                    b = io.decompress(fh.read(csize), usize, t.methods[meth])
                    raw_n[0] += len(b)
                    yield b
            ci['raw_brotli_q11w24'] = common.brotli_stream_len(blocks())  # streamed: no whole container in memory
            rd2.close()
            ci['raw_bytes'] = raw_n[0]
        ci['by_type'] = {io.CHUNK_TYPES.get(k, str(k)): v for k, v in sorted(ci['by_type'].items())}
        ci['chunk_bytes'] = sum(ci['by_type'].values())
        ci['padding'] = ci['ucas'] - ci['chunk_bytes']
        sc['containers'][c] = ci
    for pid, d in pk.items():
        if d['name'] is None:
            d['name'] = '?%016x' % pid
        d['class'] = bucket(d['cls'], d['name'])
    return sc


# ---------------------------------------------------------------------------------------------------------- web

TIER_DESKTOP = re.compile(r'(?:SP|SF)_WEBGPU_SM5')
TIER_MOBILE = re.compile(r'(?:SP|SF)_WEBGPU_ES3_1')


def web_phases(stage, files):
    """Before play: page files + the loader's cache list entries without a late flag; late: the rest of the list."""
    cache = os.path.join(stage, 'wasm-cache.json')
    man = os.path.join(stage, 'wasm-manifest.json')
    if not os.path.exists(cache) and not os.path.exists(man):
        return None
    by = {f['path']: f for f in files}
    listed = {}
    errors = []
    for src in (cache, man):
        if os.path.exists(src):
            try:
                for e in json.load(open(src, encoding='utf-8')):
                    u = e.get('url') or e.get('path', '').lstrip('/')
                    late = bool(e.get('late') or e.get('deferred') or e.get('chunk', 0))
                    listed[u] = listed.get(u, False) or late
            except Exception as e:
                errors.append('%s: %s' % (os.path.basename(src), e))
    before = [f for f in files if f['kind'] == 'page'] + [by[u] for u, late in listed.items() if u in by and not late]
    late = [by[u] for u, lt in listed.items() if u in by and lt]
    seen = set()
    before = [f for f in before if not (f['path'] in seen or seen.add(f['path']))]
    unlisted = [f for f in files if f['path'] not in listed and f['kind'] not in ('page', 'debug', 'stage_meta',
                                                                                  'run_leftovers')]

    def tot(fs, k):
        return sum((f[k] or 0) for f in fs)

    def tier_of(p):
        return 'desktop' if TIER_DESKTOP.search(p) else 'mobile' if TIER_MOBILE.search(p) else ''
    by_tier = {}
    if any(tier_of(f['path']) == 'desktop' for f in before):
        for tier in ('mobile', 'desktop'):
            fs = [f for f in before if tier_of(f['path']) in ('', tier)]
            by_tier[tier] = {'files': len(fs), 'bytes': tot(fs, 'bytes'), 'wire': tot(fs, 'wire')}
    return {'before_play': {'files': len(before), 'bytes': tot(before, 'bytes'), 'wire': tot(before, 'wire'),
                            'list': sorted((f['path'] for f in before)), 'by_tier': by_tier},
            'late': {'files': len(late), 'bytes': tot(late, 'bytes'), 'wire': tot(late, 'wire')},
            'not_in_cache_list': [f['path'] for f in unlisted],
            'list_errors': errors}


def epic_download(stage, files):
    """BuildPatchServices first-install emulation (see the measure sub-skill, section 1)."""
    CH = 1 << 20
    total = 0
    buf = bytearray()
    names = sorted((f['path'] for f in files if f['kind'] not in ('debug', 'stage_meta', 'run_leftovers')),
                   key=str.lower)

    def emit(chunk):
        z = len(zlib.compress(bytes(chunk), 9))
        keep = z if (len(chunk) - z >= 65536 and z <= 0.9 * len(chunk)) else len(chunk)
        return keep + 98
    for n in names:
        with open(os.path.join(stage, n), 'rb') as f:
            while True:
                b = f.read(CH - len(buf))
                if not b:
                    break
                buf += b
                if len(buf) == CH:
                    total += emit(buf)
                    buf = bytearray()
    if buf:
        total += emit(buf + b'\0' * (CH - len(buf)))
    return total


# ---------------------------------------------------------------------------------------------------------- report

def build_report(sc, name, top=50, paklists=None, epic=False):
    files = sc['files']
    by_kind = collections.Counter()
    by_kind_w = collections.Counter()
    by_kind_n = collections.Counter()
    for f in files:
        by_kind[f['kind']] += f['bytes']
        by_kind_w[f['kind']] += f['wire'] or 0
        by_kind_n[f['kind']] += 1
    shipped = [f for f in files if f['kind'] not in ('debug', 'stage_meta', 'run_leftovers')]
    unknown_wire = [f['path'] for f in shipped if f['wire'] is None]
    pk = sc['packages']
    by_class = collections.defaultdict(lambda: {'nonopt': 0, 'opt': 0, 'packages': 0})
    by_raw = collections.Counter()
    by_raw_n = collections.Counter()
    mounts = collections.Counter()
    f2 = collections.Counter()
    f3 = collections.Counter()
    by_chunk = collections.Counter()
    for d in pk.values():
        e = by_class[d['class']]
        e['nonopt'] += d['nonopt']
        e['opt'] += d['opt']
        e['packages'] += 1
        rc = d['cls'] or '(not parsed)'
        rc = 'BP instance' if rc.startswith('BP:') else rc
        by_raw[rc] += d['nonopt'] + d['opt']
        by_raw_n[rc] += 1
        n = d['name']
        s = d['nonopt'] + d['opt']
        mounts['/'.join(n.split('/')[:2])] += s
        f2['/'.join(n.split('/')[:3])] += s
        f3['/'.join(n.split('/')[:4])] += s
        for k in ('export', 'bulk', 'optbulk', 'mmbulk'):
            by_chunk[k] += d[k]
    cont = sc['containers']
    shader = sum(v for ci in cont.values() for k, v in ci['by_type'].items() if k in ('ShaderCodeLibrary', 'ShaderCode'))
    pkg_types = ('ExportBundleData', 'BulkData', 'OptionalBulkData', 'MemoryMappedBulkData')
    other = sum(v for ci in cont.values() for k, v in ci['by_type'].items()
                if k not in pkg_types and k not in ('ShaderCodeLibrary', 'ShaderCode'))
    paks = {}
    for f, info in sc['pak_entries'].items():
        if info.get('entries') is None:
            paks[f] = {'version': info['version'], 'encrypted_index': info['encrypted_index'], 'groups': None}
            continue
        g = collections.Counter()
        gu = collections.Counter()
        gn = collections.Counter()
        for e in info['entries']:
            k = pak_group(e['path'])
            g[k] += e['size']
            gu[k] += e['usize']
            gn[k] += 1
        paks[f] = {'version': info['version'], 'entries': len(info['entries']), 'index_bytes': info['index_bytes'],
                   'methods': info['methods'][1:],
                   'groups': [{'group': k, 'stored': v, 'uncompressed': gu[k], 'files': gn[k]} for k, v in g.most_common()],
                   'top_entries': sorted(({'path': e['path'], 'stored': e['size'], 'uncompressed': e['usize']}
                                          for e in info['entries']), key=lambda x: -x['stored'])[:top]}
    rep = common.meta('trim_report.py stage', version=1, name=name, stage=sc['stage'], commit=common.git_commit(sc['stage']))
    rep['totals'] = {
        'install': sum(f['bytes'] for f in shipped),
        'wire': sum((f['wire'] or 0) for f in shipped),
        'wire_unknown_files': len(unknown_wire),
        'containers': by_kind['containers'], 'binaries': by_kind['binaries'], 'page': by_kind['page'],
        'loose': by_kind['loose'], 'container_meta': by_kind['container_meta'],
        'package_data_nonoptional': sum(d['nonopt'] for d in pk.values()),
        'package_data_optional': sum(d['opt'] for d in pk.values()),
        'shader_code': shader, 'other_chunks': other,
        'ucas_padding': sum(ci['padding'] for ci in cont.values()),
        'excluded_debug': by_kind['debug'], 'excluded_run_leftovers': by_kind['run_leftovers'],
    }
    if any('wire_q11w24' in f for f in shipped):
        rep['totals']['wire_if_q11w24'] = sum(f.get('wire_q11w24', f['wire'] or 0) for f in shipped)
    windows = collections.Counter(f['wire_from'] for f in shipped if f['wire_from'].startswith('sibling'))
    rep['totals_note'] = 'sibling Brotli windows: ' + ', '.join('%s x%d' % (k, v) for k, v in windows.items())
    if epic:
        rep['totals']['epic_store_download'] = epic_download(sc['stage'], files)
    rep['by_kind'] = {k: {'files': by_kind_n[k], 'bytes': by_kind[k], 'wire': by_kind_w[k]} for k in by_kind}
    rep['web'] = web_phases(sc['stage'], files)
    rep['files'] = sorted(files, key=lambda f: -f['bytes'])
    rep['packages_n'] = len(pk)
    rep['class_source'] = ('main export class from export maps (%d packages unparsed)' %
                           sum(1 for d in pk.values() if not d['cls'])) if sc['classes_parsed'] else 'not parsed'
    rep['by_class'] = dict(sorted(by_class.items(), key=lambda x: -(x[1]['nonopt'] + x[1]['opt'])))
    rep['by_raw_class'] = [{'class': c, 'bytes': v, 'packages': by_raw_n[c]} for c, v in by_raw.most_common(60)]
    rep['by_chunk_type'] = dict(by_chunk)
    rep['by_mount'] = dict(mounts.most_common())
    rep['by_folder2'] = dict(f2.most_common(80))
    rep['by_folder3'] = dict(f3.most_common(120))
    rep['containers'] = cont
    rep['shader_libraries'] = [{'container': a, 'file': b, 'bytes': c} for a, b, c in sc['shader_libs']]
    # shader code chunks belong to the library written before them (IoStore writes each library's groups after its
    # header chunk): an attribution by layout, marked as such
    by_lib = collections.Counter()
    for cont in set(x[0] for x in sc.get('shader_chunks', [])):
        rows = sorted((x[1], x[2], x[3], x[4]) for x in sc['shader_chunks'] if x[0] == cont)
        libs = [r[0] for r in rows if r[1] == 8]
        code = [r[0] for r in rows if r[1] == 9]
        if len(libs) > 1 and code and max(libs) < min(code):
            # every library header precedes every shader group: the layout cannot attribute the code
            by_lib['%s: all libraries (not attributable by layout)' % cont] += sum(r[3] for r in rows if r[1] == 9)
            continue
        cur = '(before any library)'
        for (off, ty, fname, st) in rows:
            if ty == 8:
                cur = (fname or '?').rsplit('/', 1)[-1]
            elif ty == 9:
                by_lib[cur] += st
    rep['shader_code_by_library_layout'] = dict(by_lib.most_common())
    rep['paks'] = paks
    rep['top_packages'] = [{'name': d['name'], 'class': d['class'], 'cls': d['cls'], 'nonopt': d['nonopt'],
                            'opt': d['opt'], 'home': d['home']}
                           for d in sorted(pk.values(), key=lambda d: -(d['nonopt'] + d['opt']))[:top]]
    rep['export_parse_failures'] = sc['parse_fail']
    rep['notes'] = sc['notes'] + (['wire size unknown (no .br sibling, brotli not computed): ' + ', '.join(unknown_wire[:10])]
                                  if unknown_wire else [])
    if paklists:
        rep['paklists_estimate'] = paklist_groups(paklists)
    return rep


def paklist_groups(paklists):
    out = {}
    for f in sorted(os.listdir(paklists)):
        m = re.fullmatch(r'PakList_(.+)\.txt', f)
        if not m:
            continue
        g = collections.Counter()
        for line in open(os.path.join(paklists, f), encoding='utf-8-sig', errors='replace'):
            m2 = re.match(r'\s*"([^"]+)"\s+"([^"]+)"', line)
            if m2 and os.path.exists(m2.group(1)):
                g[pak_group(m2.group(2))] += os.path.getsize(m2.group(1))
        out[m.group(1)] = dict(g.most_common())
    return out


def write_packages(sc, path):
    with gzip.open(path, 'wt', encoding='utf-8', newline='\n') as f:
        f.write('pid\tname\tclass\tcls\thome\tnonopt\topt\texport\tbulk\toptbulk\tmmbulk\n')
        for pid, d in sorted(sc['packages'].items(), key=lambda x: -(x[1]['nonopt'] + x[1]['opt'])):
            f.write('%d\t%s\t%s\t%s\t%s\t%d\t%d\t%d\t%d\t%d\t%d\n' % (pid, d['name'], d['class'], d['cls'] or '',
                                                                   d['home'] or '', d['nonopt'], d['opt'], d['export'],
                                                                   d['bulk'], d['optbulk'], d['mmbulk']))


def read_packages(path):
    out = {}
    with gzip.open(path, 'rt', encoding='utf-8') as f:
        next(f)
        for line in f:
            p = line.rstrip('\n').split('\t')
            out[p[1].lower()] = {'name': p[1], 'class': p[2], 'nonopt': int(p[5]), 'opt': int(p[6])}
    return out


def mbs(x):
    return common.mb(x or 0)


def to_md(rep, top=50):
    t = rep['totals']
    L = ['# Stage size: %s' % rep['name'], '',
         '- Stage `%s` (%s); measured %s on %s; built from commit %s. %s.' % (
             rep['stage'], rep.get('config') or 'configuration not given', rep['utc'], rep['machine'], rep['commit'],
             rep['units']),
         '- Wire = the `.br` sibling a web server sends (else Brotli q11/24 computed, else unknown); install = stored '
         'bytes of every shipped file (debug files, stage manifests and run leftovers excluded).', '']
    rows = [('Install (shipped files)', t['install']), ('Wire (shipped files)', t['wire'])]
    if 'wire_if_q11w24' in t:
        rows.append(('Wire if every file were Brotli q11 / 24-bit window (--rebrotli)', t['wire_if_q11w24']))
    if rep.get('web'):
        rows += [('Web: before play (page + cache list, not late; both tiers)', rep['web']['before_play']['wire'])]
        for tier, v in (rep['web']['before_play'].get('by_tier') or {}).items():
            rows.append(('Web: before play, %s-tier player (the yardstick for that tier)' % tier, v['wire']))
        rows += [('Web: late (deferred cache entries)', rep['web']['late']['wire'])]
    if 'epic_store_download' in t:
        rows.append(('Epic store first install (BPS emulation)', t['epic_store_download']))
    L += common.md_table(['Yardstick', 'MB'], [(a, mbs(b)) for a, b in rows], 'lr')
    if rep.get('totals_note'):
        L += ['', rep['totals_note'] + '. The web yardstick is quality 11 with a 24-bit window: a smaller window costs '
              'bytes (re-Brotli, or fix the staging step\'s window).']
    raw = [(c, ci) for c, ci in rep['containers'].items() if 'raw_brotli_q11w24' in ci]
    if raw:
        L += ['', '### Containers stored uncompressed + Brotli (--raw-brotli; computed from the decoded blocks)', '']
        L += common.md_table(['Container', 'Stored now MB', 'Wire now MB', 'Raw MB', 'Raw + Brotli q11/24 MB'],
                             [(c, mbs(ci['ucas']),
                               mbs(next((f['wire'] for f in rep['files'] if f['path'].endswith(c + '.ucas')), 0)),
                               mbs(ci['raw_bytes']), mbs(ci['raw_brotli_q11w24'])) for c, ci in raw], 'lrrrr')
    L += ['', '## By kind of file', '']
    L += common.md_table(['Kind', 'Files', 'Stored MB', 'Wire MB'],
                         [(k, v['files'], mbs(v['bytes']), mbs(v['wire'])) for k, v in
                          sorted(rep['by_kind'].items(), key=lambda x: -x[1]['bytes'])], 'lrrr')
    L += ['', '## Largest files', '']
    L += common.md_table(['File', 'Kind', 'Stored MB', 'Wire MB', 'Wire from'],
                         [(f['path'], f['kind'], mbs(f['bytes']), mbs(f['wire']) if f['wire'] is not None else '?',
                           f['wire_from']) for f in rep['files'][:25]], 'llrrl')
    if rep['containers']:
        L += ['', '## Containers (stored bytes in .ucas)', '']
        L += ['Package data %s MB (optional %s), shader code %s MB, other chunks %s MB, padding %s MB; %d packages; '
              'classes: %s.' % (mbs(t['package_data_nonoptional']), mbs(t['package_data_optional']), mbs(t['shader_code']),
                                mbs(t['other_chunks']), mbs(t['ucas_padding']), rep['packages_n'], rep['class_source']), '']
        L += common.md_table(['Container', 'Opt', 'Compression', 'Packages', '.ucas MB', 'Chunk types (MB)', 'Padding MB'],
                             [(c, 'yes' if ci['optional'] else '', '/'.join(ci['methods']) or 'none', ci['packages'],
                               mbs(ci['ucas']), ', '.join('%s %s' % (k, mbs(v)) for k, v in ci['by_type'].items()),
                               mbs(ci['padding'])) for c, ci in sorted(rep['containers'].items(),
                                                                         key=lambda x: -x[1]['ucas'])], 'lllrrlr')
        L += ['', '### Package data by class', '']
        L += common.md_table(['Class', 'Packages', 'Non-optional MB', 'Optional MB'],
                             [(c, v['packages'], mbs(v['nonopt']), mbs(v['opt'])) for c, v in rep['by_class'].items()],
                             'lrrr')
        L += ['', 'By chunk type: ' + ', '.join('%s %s' % (k, mbs(v)) for k, v in rep['by_chunk_type'].items()) + ' MB.',
              '', '### Main-export classes (top 30)', '']
        L += common.md_table(['Class', 'Packages', 'MB'], [(r['class'], r['packages'], mbs(r['bytes']))
                                                           for r in rep['by_raw_class'][:30]], 'lrr')
        L += ['', '### By folder (depth 3, top 30)', '']
        L += common.md_table(['Folder', 'MB'], [(k, mbs(v)) for k, v in list(rep['by_folder3'].items())[:30]], 'lr')
        if rep.get('shader_code_by_library_layout'):
            L += ['', 'Shader code by library (attributed by container layout: the chunks after each library header): ' +
                  '; '.join('%s %s MB' % (k, mbs(v)) for k, v in rep['shader_code_by_library_layout'].items()) + '.']
        if rep['shader_libraries']:
            L += ['', 'Shader libraries: ' + '; '.join('%s %s MB' % (s['file'].rsplit('/', 1)[-1], mbs(s['bytes']))
                                                     for s in rep['shader_libraries']) + '.']
        L += ['', '### Top packages', '']
        L += common.md_table(['#', 'MB', 'Optional MB', 'Class', 'Main export', 'Package'],
                             [(i, mbs(p['nonopt']), mbs(p['opt']), p['class'], p['cls'] or '', p['name'])
                              for i, p in enumerate(rep['top_packages'][:top], 1)], 'rrrlll')
    for f, p in rep['paks'].items():
        L += ['', '## %s (pak v%d)' % (f, p['version']), '']
        if not p['groups']:
            L.append('Index encrypted: use --paklists (the staging response files).')
            continue
        L += ['%d entries, index %s MB, compression %s.' % (p['entries'], mbs(p['index_bytes']),
                                                             '/'.join(p['methods']) or 'none'), '']
        L += common.md_table(['Group', 'Files', 'Stored MB', 'Uncompressed MB'],
                             [(g['group'], g['files'], mbs(g['stored']), mbs(g['uncompressed'])) for g in p['groups'][:25]],
                             'lrrr')
        L += ['', 'Largest entries: ' + '; '.join('`%s` %s' % (e['path'].replace('../../../', ''), mbs(e['stored']))
                                                for e in p['top_entries'][:15]) + ' MB.']
    if rep.get('web'):
        w = rep['web']
        L += ['', '## Web phases', '',
              'Before play: %d files, %s MB stored, %s MB wire. Late: %d files, %s MB wire.' % (
                  w['before_play']['files'], mbs(w['before_play']['bytes']), mbs(w['before_play']['wire']),
                  w['late']['files'], mbs(w['late']['wire']))]
        if w.get('list_errors'):
            L.append('**The loader lists could not be read, so before-play is incomplete:** ' + '; '.join(w['list_errors']))
        if w['not_in_cache_list']:
            L.append('Shipped but not in the cache list (fetched on demand or never): ' +
                     ', '.join('`%s`' % x for x in w['not_in_cache_list'][:20]))
    if rep.get('compare'):
        L += cmp_md(rep['compare'])
    if rep['notes']:
        L += ['', '## Notes', ''] + ['- ' + n for n in rep['notes'][:40]]
    return '\n'.join(L) + '\n'


# ---------------------------------------------------------------------------------------------------------- compare

def compare(new, pk_new, old, pk_old, top=50):
    out = {'old': old['name'], 'new': new['name'], 'totals': {}, 'by_class': {}, 'by_kind': {}}
    for k, v in new['totals'].items():
        if isinstance(v, (int, float)):
            out['totals'][k] = (old['totals'].get(k, 0), v)
    for k in set(new['by_kind']) | set(old['by_kind']):
        out['by_kind'][k] = (old['by_kind'].get(k, {}).get('wire', 0), new['by_kind'].get(k, {}).get('wire', 0))
    for c in set(new['by_class']) | set(old['by_class']):
        z = {'nonopt': 0, 'opt': 0, 'packages': 0}
        out['by_class'][c] = {'old': old['by_class'].get(c, z), 'new': new['by_class'].get(c, z)}

    def s(v):
        return v['nonopt'] + v['opt']
    app = [v for k, v in pk_new.items() if k not in pk_old]
    van = [v for k, v in pk_old.items() if k not in pk_new]
    out['appeared'] = [(v['name'], v['class'], s(v)) for v in sorted(app, key=lambda v: -s(v))[:top]]
    out['vanished'] = [(v['name'], v['class'], s(v)) for v in sorted(van, key=lambda v: -s(v))[:top]]
    out['appeared_n'], out['vanished_n'] = len(app), len(van)
    out['appeared_bytes'], out['vanished_bytes'] = sum(s(v) for v in app), sum(s(v) for v in van)
    return out


def cmp_md(c):
    L = ['', '## Compare %s -> %s' % (c['old'], c['new']), '']
    L += common.md_table(['Total', 'Old MB', 'New MB', 'Delta MB'],
                         [(k, mbs(o), mbs(n), mbs(n - o)) for k, (o, n) in c['totals'].items() if o or n], 'lrrr')
    L += ['', 'Wire by kind: ' + '; '.join('%s %s -> %s' % (k, mbs(o), mbs(n)) for k, (o, n) in c['by_kind'].items()) + ' MB.',
          '']
    L += common.md_table(['Class', 'Old MB', 'New MB', 'Delta MB'],
                         [(k, mbs(v['old']['nonopt'] + v['old']['opt']), mbs(v['new']['nonopt'] + v['new']['opt']),
                           mbs(v['new']['nonopt'] + v['new']['opt'] - v['old']['nonopt'] - v['old']['opt']))
                          for k, v in c['by_class'].items()], 'lrrr')
    L += ['', 'Packages: %d appeared (%s MB), %d vanished (%s MB).' % (c['appeared_n'], mbs(c['appeared_bytes']),
                                                                       c['vanished_n'], mbs(c['vanished_bytes']))]
    for title, rows in (('Appeared', c['appeared']), ('Vanished', c['vanished'])):
        if rows:
            L += ['', '### ' + title, '']
            L += common.md_table(['MB', 'Class', 'Package'], [(mbs(b), cl, n) for n, cl, b in rows[:25]], 'rll')
    return L


def load_other(path, top):
    if os.path.isdir(path):
        sc = scan(path)
        rep = build_report(sc, os.path.basename(path), top)
        return rep, {d['name'].lower(): d for d in sc['packages'].values()}
    rep = json.load(open(path, encoding='utf-8'))
    pp = rep.get('packages_file')
    return rep, (read_packages(pp) if pp and os.path.exists(pp) else {})


# ---------------------------------------------------------------------------------------------------------- ledger

def ledger_load(path):
    return json.load(open(path, encoding='utf-8')) if os.path.exists(path) else {'rows': []}


def ledger_add(a):
    rep = json.load(open(a.report, encoding='utf-8'))
    led = ledger_load(a.ledger)
    t = rep['totals']
    row = {'step': a.step, 'note': a.note, 'verdict': 'keep' if a.keep else ('revert' if a.revert else 'measured'),
           'utc': rep['utc'], 'machine': rep['machine'], 'commit': rep.get('commit'), 'stage': rep['stage'],
           'report': os.path.abspath(a.report), 'install': t['install'], 'wire': t['wire'],
           'before_play': (rep.get('web') or {}).get('before_play', {}).get('wire'),
           'epic': t.get('epic_store_download'), 'binaries': t['binaries'], 'containers': t['containers']}
    led['rows'].append(row)
    common.write_json(a.ledger, led)
    print('ledger: row %s added (%d rows)' % (a.step, len(led['rows'])))
    return 0


def ledger_render(a):
    led = ledger_load(a.ledger)
    rows = led['rows']
    L = ['# Trim ledger', '', 'MB = 10^6 bytes; each row is one measured stage.', '']
    prev = None
    tab = []
    for r in rows:
        d = (r['wire'] - prev['wire']) if prev else 0
        tab.append((r['step'], r['note'], r['verdict'], mbs(r['wire']), ('%+.2f' % (d / 1e6)) if prev else '',
                    mbs(r['before_play']) if r.get('before_play') is not None else '', mbs(r['install']),
                    mbs(r['epic']) if r.get('epic') else '', r.get('commit') or '', r['utc'], r['machine']))
        if r['verdict'] != 'revert':
            prev = r
    L += common.md_table(['Step', 'Lever', 'Verdict', 'Wire MB', 'Delta vs last kept', 'Before play MB', 'Install MB',
                          'Epic MB', 'Commit', 'UTC', 'Machine'], tab, 'lllrrrrrlll')
    md = '\n'.join(L) + '\n'
    if a.md:
        common.write_text(a.md, md)
    print(md)
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    s = sub.add_parser('stage')
    s.add_argument('stage')
    s.add_argument('--name')
    s.add_argument('--json')
    s.add_argument('--md')
    s.add_argument('--packages', help='per-package table (.tsv.gz); default next to --json')
    s.add_argument('--compare')
    s.add_argument('--top', type=int, default=50)
    s.add_argument('--no-classes', action='store_true')
    s.add_argument('--paklists')
    s.add_argument('--epic', action='store_true')
    s.add_argument('--compute-brotli', action='store_true')
    s.add_argument('--rebrotli', action='store_true',
                   help='also Brotli every file whose sibling is not quality 11 / 24-bit window (slow: minutes per 100 MB)')
    s.add_argument('--raw-brotli', action='store_true',
                   help='also Brotli each container decoded (the wire cost of storing it uncompressed; slow)')
    s.add_argument('--commit', help='engine/project commit the stage was built from (recorded in the report)')
    s.add_argument('--config', help='build configuration of the stage, e.g. Shipping (recorded in the report)')
    lg = sub.add_parser('ledger')
    lsub = lg.add_subparsers(dest='lcmd', required=True)
    la = lsub.add_parser('add')
    la.add_argument('report')
    la.add_argument('--ledger', required=True)
    la.add_argument('--step', required=True)
    la.add_argument('--note', required=True)
    la.add_argument('--keep', action='store_true')
    la.add_argument('--revert', action='store_true')
    lr = lsub.add_parser('render')
    lr.add_argument('--ledger', required=True)
    lr.add_argument('--md')
    a = ap.parse_args()
    if a.cmd == 'ledger':
        return ledger_add(a) if a.lcmd == 'add' else ledger_render(a)
    stage = os.path.abspath(a.stage)
    name = a.name or (os.path.basename(os.path.dirname(stage)) if os.path.basename(stage) in (
        'Wasm', 'Windows', 'WindowsClient', 'Win64', 'Linux') else os.path.basename(stage))
    sc = scan(stage, classes=not a.no_classes, compute_brotli=a.compute_brotli, rebrotli=a.rebrotli,
              raw_brotli=a.raw_brotli)
    rep = build_report(sc, name, a.top, a.paklists, a.epic)
    if a.commit:
        rep['commit'] = a.commit
    rep['config'] = a.config
    pkpath = a.packages or (os.path.splitext(a.json)[0] + '.packages.tsv.gz' if a.json else None)
    if pkpath:
        write_packages(sc, pkpath)
        rep['packages_file'] = os.path.abspath(pkpath)
    if a.compare:
        orep, opk = load_other(a.compare, a.top)
        rep['compare'] = compare(rep, {d['name'].lower(): d for d in sc['packages'].values()}, orep, opk, a.top)
    if a.json:
        common.write_json(a.json, rep)
    md = to_md(rep, a.top)
    if a.md:
        common.write_text(a.md, md)
    print(md.split('\n## By kind of file')[0])
    return 0


if __name__ == '__main__':
    sys.exit(main())
