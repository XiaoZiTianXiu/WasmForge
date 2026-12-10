#!/usr/bin/env python3
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Release hygiene for a public Wasm stage. Scans the folder a host would serve and reports what must not go
public: debug files (symbol maps, UAT's file manifests, build stamps), secret-shaped strings (private keys, cloud keys,
JWT-shaped tokens), build-machine paths (drive and home-folder paths, absolute engine and project source paths, Dawn/Tint
source paths from shader compiler errors, Perforce depot paths, the workspace root), user and host names, and a missing
third-party notice. The deploy tool runs it before every upload; a finding stops the upload, a warning does not.

Every file a host serves is scanned, cooked data (.pak/.ucas/.utoc) and the wasm included, as raw bytes (ASCII/UTF-8) and
as UTF-16 text (TCHAR is char16_t on Wasm, so TEXT(__FILE__) and wide asserts are UTF-16LE; big-endian runs are labelled
UTF-16BE). Compressed pak/IoStore blocks are not inflated: a stage cooked with compression is only scanned where it is raw.
A symbolic link in the stage is a finding and is not followed (a host or an upload serves what it points to). A secret is
reported by its kind with its first four characters and its length, never in full. A file served only as .br is inflated to a
temporary file, at most MAX_INFLATE bytes (larger: a finding, not scanned).

    python release_scan.py <stage folder> [--json report.json] [--deny-host <regex>]... [--deny-user <name>]...
                           [--deny-root <path>]... [--allow <regex>]...
    python release_scan.py --self-test

Exit codes: 0 no findings, 1 findings, 2 usage. Stdlib only.
"""
import argparse
import json
import os
import re
import socket
import stat
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))

# Files that never belong in a public stage (UAT's debug split moves them to "<stage>-Debug")
DEBUG_FILES = [
    (re.compile(r'\.js\.symbols$', re.I), 'symbol map (function names of the whole game)'),
    (re.compile(r'\.(pdb|map|debug\.wasm|dwp)$', re.I), 'debug information'),
    (re.compile(r'(^|/)Manifest_[^/]*\.txt$', re.I), "UAT's staged-file manifest (local paths)"),
    (re.compile(r'(^|/)build-stamp\.json$', re.I), 'build stamp (names the build machine)'),
    (re.compile(r'(^|/)Saved/', re.I), 'a Saved folder (logs, crash dumps)'),
    (re.compile(r'\.psym$', re.I), "crash symbol file (Breakpad .psym: function and source names; the crash backend's, not the site's)"),
    (re.compile(r'(^|/)Build\.version$', re.I), "the engine's Build.version (-archivemetadata: branch and changelist)"),
]

# Strings that must not ship. (pattern, kind, severity)
SECRETS = [
    (rb'-----BEGIN (?:RSA |EC |DSA |OPENSSH |ENCRYPTED )?PRIVATE KEY-----', 'private key block', 'finding'),
    (rb'AKIA[0-9A-Z]{16}', 'AWS access key id', 'finding'),
    (rb'ASIA[0-9A-Z]{16}', 'AWS temporary key id', 'finding'),
    # no letter or digit on either side: 39 characters inside a longer run of them (shader archives, cooked data) are chance
    (rb'(?<![0-9A-Za-z])AIza[0-9A-Za-z_\-]{35}(?![0-9A-Za-z])', 'Google API key', 'finding'),
    (rb'(?:ghp|gho|ghu|ghs|ghr)_[0-9A-Za-z]{36}', 'GitHub token', 'finding'),
    (rb'xox[abprs]-[0-9A-Za-z\-]{10,}', 'Slack token', 'finding'),
    (rb'eyJ[A-Za-z0-9_\-]{8,}\.eyJ[A-Za-z0-9_\-]{8,}\.[A-Za-z0-9_\-]{8,}', 'JWT-shaped token', 'finding'),
    (rb'-----BEGIN PUBLIC KEY-----', 'public key block (check it is meant to ship)', 'warning'),
]

def _ci(word):
    """a case-insensitive literal as character classes (fast, unlike (?i) with a lookbehind at every byte)"""
    return b''.join(b'[%s%s]' % (re.escape(c.upper()).encode(), re.escape(c.lower()).encode()) if c.isalpha()
                    else re.escape(c).encode() for c in word)


# Path pieces. An absolute root: a drive letter (C:\ or c:/, not UBA's Z:/UEVFS) or a POSIX root ("/x/" not preceded by a
# word, a dot, a colon or a slash, so "../../Engine", "/Engine/Source/..." (a staged or virtual path), "https://..." and
# "//depot" are not roots)
_DRIVE = rb'(?<![A-Za-z0-9])(?![Zz]:[\\/]UEVFS)[A-Za-z]:[\\/]'
_POSIX = rb'(?<![\w.:/\\])/[^\x00-\x20"\'<>|*?:\\/]{1,80}/'
_DIRS = rb'(?:[^\x00-\x1f"\'<>|*?:\\/]{1,80}[\\/]){0,16}?'      # folders between the root and the marker
_REST = rb'[^\x00-\x1f"\'<>|*?]{1,160}'                         # the rest of a path (a drive path may hold spaces)
_REST_WORD = rb'[^\x00-\x20"\'<>|*?]{1,160}'                    # the rest of a path up to a space (compiler messages)
_SEP = rb'[\\/]'
_DAWN = rb'(?:' + _ci('dawn') + rb'|' + _ci('tint') + rb')'
_SRC = rb'(?:' + _ci('source') + rb'|' + _ci('plugins') + rb')'

# A build machine's paths, most specific first: a hit is reported once, under the first kind whose span covers it.
# (pattern, kind, needle): the pattern runs only around the needle's hits (most patterns start with a lookbehind)
PATHS = [
    # Dawn/Tint sources: a shader compiler error (Tint's ICE quotes __FILE__) cooked into shader code
    (rb'(?:' + _DRIVE + rb'|' + _POSIX + rb')' + _DIRS + _DAWN + _SEP + _REST_WORD, 'Dawn/Tint source path', _SEP + _DAWN + _SEP),
    (rb'(?<![\w.\\/])(?:' + _ci('third_party') + _SEP + rb')?(?:' + _ci('dawn') + _SEP + rb')?' + _ci('src') + _SEP + _DAWN + _SEP
     + rb'[\w.\-\\/]{1,160}', 'Dawn/Tint source path', _SEP + _DAWN + _SEP),
    # absolute paths into an engine's or a project's sources (TEXT(__FILE__), check(), ensure())
    (rb'(?:' + _DRIVE + rb'|' + _POSIX + rb')' + _DIRS + _ci('engine') + _SEP + rb'(?:' + _ci('source') + rb'|' + _ci('platforms')
     + rb'|' + _ci('plugins') + rb')' + _SEP + _REST, 'absolute engine source path', _SEP + _ci('engine') + _SEP),
    (_DRIVE + _DIRS + _SRC + _SEP + _REST, 'absolute project source path', _SEP + _SRC + _SEP),
    (rb'(?<![\w.:/\\])/(?:' + rb'|'.join(_ci(w) for w in ('home', 'users', 'mnt', 'opt', 'build', 'work', 'src', 'tmp', 'var'))
     + rb')/' + _DIRS + _SRC + rb'/' + _REST, 'absolute project source path', rb'/' + _SRC + rb'/'),
    # any drive path under a usual top folder (C:/Users/..., D:/Projects/...), a home folder
    (_DRIVE + rb'(?:Users|Projects|Tools|UEVFS|Builds|Work|src|git|p4|Perforce)[\\/][^\x00-\x1f"\'<>|]{1,120}', 'build-machine path',
     rb':[\\/]'),
    # a capitalized user name (../../Users/Jane.Doe) counts unless a folder-name character comes right before it, so
    # /Game/UI/Users/Card and /Game/C++/Users/Card are not one; anything else (a slash, a quote, binary) may be a root
    (rb'(?:(?<![\w\-+~#$%&@!^])/(?:home|Users)/[A-Za-z][A-Za-z0-9._\-]{1,31}|/(?:home|Users)/[a-z][a-z0-9._\-]{1,31})'
     rb'/[^\x00-\x1f"\'<>| ]{1,120}', 'home-folder path', rb'/(?:home|Users)/'),
    # Perforce depot paths (//UE5/Release-5.8/..., //depot/...; "//Engine/..." is a soft object path, not a depot)
    (rb'(?<![\w:/\\])//(?:depot|UE[3-9]|Fortnite|FortniteGame|Restricted|Partners|Internal)/[\w.\-/]{2,160}', 'Perforce depot path',
     rb'//'),
]
# UBA's virtual build root (-VFS): names no machine, so a warning; a real drive path stays a finding
UEVFS = (rb'Z:[\\/]UEVFS[\\/][^\x00-\x1f"\'<>|]{1,120}', 'virtual build path (UBA -VFS root)')
# Paths in stock engine content or engine test code that ship in every stage and name no machine of ours: warnings, not
# findings
STOCK = [
    (rb'^F:\\Perforce\\Releases\\4\.24\\Engine\\Content\\Slate\\Fonts\\', "stock engine content path (Epic's 4.24 font import)"),
    # the literals of Core's DirectoryTreeTest.cpp (WITH_TESTS builds such as EngineTest), whole paths only
    (rb'^[DdEe]:([\\/])root1?\1(?:Project|Engine)(?:\1(?:Content|Plugins|Plugin[12]|Dir2|Sub|Foo|Foo-Bar|Leaf|Path[12]\.uasset))*\1?\Z',
     'engine unit test fixture path (Core DirectoryTreeTest)'),
]

# Every file is scanned except media that cannot carry a build path (an allow list missed loose shader
# libraries, .ushaderbytecode, and the loose .uasset/.uexp/.ubulk of an unpackaged Launch On stage)
SKIP_EXT = re.compile(r'\.(png|jpe?g|gif|webp|avif|ico|bmp|ogg|opus|mp3|wav|mp4|webm)$', re.I)
UTF16_RUN = re.compile(rb'(?:[\x20-\x7e]\x00){4,}')   # also sees UTF-16BE text, one byte later (labelled by alignment)
CHUNK = 64 << 20
OVERLAP = 8 << 10   # longer than any match (UTF-16 doubles it)
MAX_EXAMPLES = 5
# A .br served without its uncompressed file is inflated at most this far (a small .br can inflate to gigabytes)
MAX_INFLATE = 1 << 30
SECRET_KINDS = tuple(kind for _p, kind, _s in SECRETS)


SECRET_RE = re.compile(b'|'.join(b'(?:' + p + b')' for p, _kind, _s in SECRETS))


def _masked(text):
    return f'{text[:4]}... ({len(text)} characters)'


def _example(kind, hit):
    """A report's example of a hit: a secret's first four characters and its length (the report goes to logs and CI output),
    anything else (a path, a name) its first 100 characters, with any secret inside it masked the same way (a path can hold a
    key)"""
    text = hit.decode('latin-1')
    if kind.startswith(SECRET_KINDS):
        return _masked(text)
    return SECRET_RE.sub(lambda m: _masked(m.group(0).decode('latin-1')).encode('latin-1'), hit).decode('latin-1')[:100]


def _inflate_br(path, out, limit):
    """Inflate the Brotli file at path into the open file out, at most limit bytes: True when it fit, False when it would not
    (out then holds the first limit bytes)"""
    import brotli
    d = brotli.Decompressor()
    total = 0

    def emit(data):
        nonlocal total
        total += len(data)
        if total > limit:
            return False
        out.write(data)
        return True

    try:   # brotli 1.1+: the output of one call is bounded; older modules: small inputs keep each call's output small
        d.process(b'', output_buffer_limit=1 << 20)
        bounded = True
    except TypeError:
        bounded = False
    with open(path, 'rb') as f:
        while True:
            data = f.read(1 << 14)
            if not data:
                break
            if bounded:
                piece = d.process(data, output_buffer_limit=1 << 20)
                if not emit(piece):
                    return False
                while not d.can_accept_more_data():
                    if not emit(d.process(b'', output_buffer_limit=1 << 20)):
                        return False
            else:
                for i in range(0, len(data), 256):
                    if not emit(d.process(data[i:i + 256])):
                        return False
    # an empty or truncated stream raises nothing: it just never reaches its end, and the browser cannot decode it either
    if hasattr(d, 'is_finished') and not d.is_finished():
        raise brotli.error('the stream ends before its last block (empty or truncated)')
    return True


def default_hosts():
    names = set()
    for n in (os.environ.get('COMPUTERNAME'), socket.gethostname()):
        if n and len(n) >= 4:
            names.add(re.escape(n.split('.')[0]))
    return names


def default_users():
    """This machine's user name (a cook's paths and logs carry it)"""
    names = set()
    for n in (os.environ.get('USERNAME'), os.environ.get('USER')):
        if n and len(n) >= 4 and n.lower() not in ('root', 'admin', 'user', 'system', 'runner', 'builder'):
            names.add(n)
    return sorted(names)


def default_roots():
    """The workspace roots: the engine tree this tool runs from, P4ROOT"""
    roots = set()
    tree = os.path.normpath(os.path.join(HERE, *(['..'] * 6)))   # <root>/Engine/Platforms/Wasm/Build/Tools/deploy
    if os.path.isdir(os.path.join(tree, 'Engine')):
        roots.add(tree)
    if os.environ.get('P4ROOT'):
        roots.add(os.path.normpath(os.environ['P4ROOT']))
    return sorted(r for r in roots if len(r) > 3)


# What may stand right before a root's leading separator: anything but a folder-name character or a separator (those make it the
# tail of a longer path, /home/ci/workspace or Plugins/Workspace), and "file://" or "file://localhost" (a file URL, also
# JSON-escaped)
_LOCALHOST = rb'[Ll][Oo][Cc][Aa][Ll][Hh][Oo][Ss][Tt]'
_ROOT_BEFORE = (rb'(?:(?<![\w.\-~$+@%#!&\\/])|(?<=[Ff][Ii][Ll][Ee]://)|(?<=[Ff][Ii][Ll][Ee]:\\/\\/)'
                rb'|(?<=[Ff][Ii][Ll][Ee]://' + _LOCALHOST + rb')|(?<=[Ff][Ii][Ll][Ee]:\\/\\/' + _LOCALHOST + rb'))')


def _root_regex(root):
    """A root in either slash style and any case, and the needle for it (its last folder). The root matches as a path only:
    its drive letter and colon, its UNC prefix or its leading separator is part of the match (single or JSON-escaped), so a
    one-folder root such as /workspace is not the bare word, and a root that only continues a longer path does not match."""
    names = [p for p in re.split(r'[\\/]+', root) if p]
    if re.match(r'[A-Za-z]:$', names[0]):
        lead = rb'(?<![A-Za-z0-9])'                       # E:\Work: the drive letter and colon lead
    elif re.match(r'[\\/]{2}[^\\/]', root):
        lead = _ROOT_BEFORE + rb'[\\/]{2,4}'               # \\server\share: the UNC prefix (doubled when JSON-escaped)
    else:
        lead = _ROOT_BEFORE + rb'[\\/]{1,2}'               # /workspace: the leading separator
    regex = (lead + rb'[\\/]{1,2}'.join(_ci(p) for p in names)
             + rb'(?![A-Za-z0-9_.\-])(?:[\\/][^\x00-\x1f"\'<>|]{0,120})?')
    return regex, _ci(names[-1])


def _checks(deny_hosts, deny_users, deny_roots):
    """[(regex, kind, severity, group, needle)]: hits of one group are reported once, under the first kind that covers
    them; a check with a needle runs only around the needle's hits"""
    checks = [(re.compile(p), kind, sev, None, None) for p, kind, sev in SECRETS]
    checks += [(re.compile(UEVFS[0]), UEVFS[1], 'warning', None, None)]
    checks += [(re.compile(p), kind, 'finding', 'path', needle and re.compile(needle)) for p, kind, needle in PATHS]
    for r in deny_roots:
        regex, needle = _root_regex(r)
        checks.append((re.compile(regex), 'workspace root ' + r, 'finding', 'path', re.compile(needle)))
    # host names are regexes (--deny-host); (?i) applies to the token only, the needle-free search stays fast enough
    checks += [(re.compile(rb'(?<![A-Za-z0-9])(?i:' + h.encode() + rb')(?![A-Za-z0-9])'), 'host name ' + h, 'finding', None,
                None) for h in deny_hosts]
    checks += [(re.compile(rb'(?<![A-Za-z0-9])' + _ci(u) + rb'(?![A-Za-z0-9])'), 'user name ' + u, 'finding', None,
                re.compile(_ci(u))) for u in deny_users]
    return checks


NEAR_BEFORE, NEAR_AFTER = 1600, 400   # a pattern's reach before its needle (root and folders) and after it


def _spans(text, needle):
    """merged (start, end) ranges of text around the needle's hits"""
    out = []
    for m in needle.finditer(text):
        s, e = max(0, m.start() - NEAR_BEFORE), min(len(text), m.end() + NEAR_AFTER)
        if out and s <= out[-1][1]:
            out[-1] = (out[-1][0], e)
        else:
            out.append((s, e))
    return out


def _windows(path):
    """(data, base, lo, hi): the file in chunks; a hit counts in the window that holds its start in [lo, hi)"""
    size = os.path.getsize(path)
    with open(path, 'rb') as f:
        lo = 0
        while lo < size or (lo == 0 and size == 0):
            base = max(0, lo - OVERLAP)
            f.seek(base)
            hi = min(size, lo + CHUNK)
            data = f.read(hi + OVERLAP - base)
            yield data, base, lo, hi
            if hi >= size:
                break
            lo = hi


def _views(data, base, lo, hi):
    """(encoding, text, position of text[i] in the file, step): the raw bytes and the UTF-16 runs"""
    yield '', data, base, 1
    for m in UTF16_RUN.finditer(data):
        start = base + m.start()
        if start + (m.end() - m.start()) <= lo - OVERLAP // 2 or start >= hi + OVERLAP // 2:
            continue
        # one zero byte before the run (not a terminator pair) is a big-endian string's first high byte; little-endian otherwise
        be = m.start() > 0 and data[m.start() - 1] == 0 and (m.start() < 2 or data[m.start() - 2] != 0)
        yield (' (UTF-16BE)' if be else ' (UTF-16LE)'), m.group(0)[0::2], start, 2


def scan_file(path, checks, allow_re):
    """{(kind, severity): [hit strings]} of one file"""
    out = {}
    for data, base, lo, hi in _windows(path):
        for enc, text, at, step in _views(data, base, lo, hi):
            taken = []   # spans (file positions) of the path group's hits in this view
            for regex, kind, severity, group, needle in checks:
                spans = _spans(text, needle) if needle else [(0, len(text))]
                for m in (m for s, e in spans for m in regex.finditer(text, s, e)):
                    pos = at + m.start() * step
                    if not lo <= pos < hi and not (hi == lo == 0):
                        continue
                    hit = m.group(0)
                    if any(a.search(hit) for a in allow_re):
                        continue
                    if group:
                        end = at + m.end() * step
                        if any(s < end and pos < e for s, e in taken):
                            continue
                        taken.append((pos, end))
                    stock = next((why for p, why in STOCK if re.search(p, hit)), None)
                    key = (stock + enc, 'warning') if stock else (kind + enc, severity)
                    out.setdefault(key, []).append(hit)
    return out


def _scan_br(path, rel, checks, allow_re):
    """Findings of a Brotli file whose uncompressed copy is not in the stage (decompressed to a temporary file)."""
    try:
        import brotli
    except ImportError:
        return [{'kind': 'compressed-only file not scanned (no brotli module)', 'file': rel, 'count': 1, 'examples': [],
                 'severity': 'warning'}]
    fd, tmp = tempfile.mkstemp(suffix='.scan')
    try:
        with os.fdopen(fd, 'wb') as f:
            fits = _inflate_br(path, f, MAX_INFLATE)
        if not fits:
            return [{'kind': f'compressed-only file inflates past {MAX_INFLATE >> 20} MiB: not scanned', 'file': rel, 'count': 1,
                     'examples': [], 'severity': 'finding'}]
        return [{'kind': kind, 'file': rel, 'count': len(hits), 'severity': severity,
                 'examples': sorted(set(_example(kind, h) for h in hits))[:MAX_EXAMPLES]}
                for (kind, severity), hits in scan_file(tmp, checks, allow_re).items()]
    except brotli.error as error:
        return [{'kind': f'compressed-only file is not valid Brotli ({error}): not scanned', 'file': rel, 'count': 1,
                 'examples': [], 'severity': 'finding'}]
    finally:
        os.remove(tmp)


def _is_link(path):
    """A symbolic link, or any other reparse point (a Windows junction, which os.path.islink does not report)"""
    if os.path.islink(path):
        return True
    try:
        attributes = getattr(os.lstat(path), 'st_file_attributes', None)
    except OSError:
        return False
    if attributes is None:   # not Windows: islink above is the whole answer
        return False
    return bool(attributes & getattr(stat, 'FILE_ATTRIBUTE_REPARSE_POINT', 0x400))


def scan(stage, deny_hosts=(), allow=(), deny_users=None, deny_roots=None):
    """Returns {'findings': [...], 'warnings': [...], 'files': n}. Each item: {kind, file, count, examples}.
    deny_users / deny_roots default to this machine's user name and workspace roots (pass [] for none)."""
    findings, warnings = [], []
    allow_re = [re.compile(a.encode()) for a in allow]
    checks = _checks(deny_hosts, default_users() if deny_users is None else deny_users,
                     default_roots() if deny_roots is None else deny_roots)
    files = 0
    has_notice = False
    for root, dirs, names in os.walk(stage):
        # a link is never followed (a linked folder is not entered, a linked file is not read): it is a finding itself
        for name in sorted(dirs + names):
            path = os.path.join(root, name)
            if _is_link(path):
                findings.append({'kind': 'symbolic link (a host or an upload serves what it points to; not followed)',
                                 'file': os.path.relpath(path, stage).replace('\\', '/'), 'count': 1, 'examples': []})
        # os.walk does not follow symbolic links, but before Python 3.12 it enters a Windows junction as a folder
        dirs[:] = [n for n in dirs if not _is_link(os.path.join(root, n))]
        for name in sorted(names):
            path = os.path.join(root, name)
            rel = os.path.relpath(path, stage).replace('\\', '/')
            if _is_link(path):
                continue
            if rel.endswith('.tail'):
                continue   # container tails of files scanned themselves
            if rel.endswith('.br'):
                if os.path.exists(path[:-3]):
                    continue   # the compressed copy of a file scanned itself
                # served only compressed: scan what the browser gets, and its name as the browser sees it
                files += 1
                for pattern, why in DEBUG_FILES:
                    if pattern.search(rel[:-3]):
                        findings.append({'kind': 'debug file: ' + why, 'file': rel, 'count': 1, 'examples': []})
                        break
                if SKIP_EXT.search(rel[:-3]):
                    continue
                for item in _scan_br(path, rel, checks, allow_re):
                    (findings if item.pop('severity') == 'finding' else warnings).append(item)
                continue
            files += 1
            if re.search(r'(^|/)(NOTICES|THIRD[-_]PARTY[^/]*|LICENSES?)(\.txt|\.md)?$', rel, re.I):
                has_notice = True
            for pattern, why in DEBUG_FILES:
                if pattern.search(rel):
                    findings.append({'kind': 'debug file: ' + why, 'file': rel, 'count': 1, 'examples': []})
                    break
            if SKIP_EXT.search(rel):
                continue
            for (kind, severity), hits in scan_file(path, checks, allow_re).items():
                item = {'kind': kind, 'file': rel, 'count': len(hits),
                        'examples': sorted(set(_example(kind, h) for h in hits))[:MAX_EXAMPLES]}
                (findings if severity == 'finding' else warnings).append(item)
    if not has_notice:
        warnings.append({'kind': 'no third-party notice (NOTICES.txt) in the stage', 'file': '', 'count': 1, 'examples': []})
    return {'stage': os.path.abspath(stage), 'files': files, 'findings': findings, 'warnings': warnings}


def report_text(r):
    lines = [f"release scan of {r['stage']}: {r['files']} files, {len(r['findings'])} findings, {len(r['warnings'])} warnings"]
    for tag, items in (('FINDING', r['findings']), ('warning', r['warnings'])):
        for i in items:
            ex = ('; e.g. ' + ' | '.join(i['examples'])) if i['examples'] else ''
            lines.append(f"  {tag} {i['kind']}: {i['file']} ({i['count']}){ex}")
    return '\n'.join(lines)


def self_test():
    ok = True

    def expect(cond, what):
        nonlocal ok
        ok &= bool(cond)
        print(('pass ' if cond else 'FAIL ') + what)

    def u16(s, be=False):
        return s.encode('utf-16-be' if be else 'utf-16-le') + b'\x00\x00'

    def one(d, name, data, **kw):
        """the scan of a stage holding NOTICES.txt and one planted file"""
        os.makedirs(d)
        open(os.path.join(d, 'NOTICES.txt'), 'w').write('third-party notices')
        os.makedirs(os.path.dirname(os.path.join(d, name)), exist_ok=True)
        with open(os.path.join(d, name), 'wb') as f:
            f.write(data)
        kw.setdefault('deny_hosts', ['BUILDHOST01'])
        kw.setdefault('deny_users', ['jane.doe'])
        kw.setdefault('deny_roots', [])
        return scan(d, **kw)

    def kinds(r, key='findings'):
        return [i['kind'] for i in r[key]]

    with tempfile.TemporaryDirectory() as d:
        clean = os.path.join(d, 'clean')
        os.makedirs(os.path.join(clean, 'Game', 'Binaries', 'Wasm'))
        os.makedirs(os.path.join(clean, 'Game', 'Content', 'Paks'))
        open(os.path.join(clean, 'index.html'), 'w').write('<html><title>Game</title></html>')
        open(os.path.join(clean, 'NOTICES.txt'), 'w').write('third-party notices')
        open(os.path.join(clean, 'Game', 'Binaries', 'Wasm', 'Game.js'), 'w').write(
            'var a = "/Game/Maps/Start"; var u = "https://cdn.example.com/Engine/Source/x.js"; var r = "//cdn.example.com/a";')
        # what a clean cook holds: virtual and relative paths, in UTF-8 and UTF-16
        with open(os.path.join(clean, 'Game', 'Content', 'Paks', 'Game-Wasm.ucas'), 'wb') as f:
            f.write(b'/Engine/Private/CapsuleShadowShaders.usf\x00../../../Engine/Source/Runtime/Core/Private/Misc.cpp\x00'
                    + u16('../../../Engine/Plugins/Foo/Source/Foo/Private/Foo.cpp') + u16('/Script/Engine.Actor')
                    + b'// stub Global/FCapsuleShadowingCS/3:/Engine/Private/CapsuleShadowShaders.usf|CapsuleShadowingCS: '
                    b'warning: WGSL stub: WGSL: Tint failed (-1073740791): validate.cc:78 internal compiler error\n'
                    # seen in the Shipping stage: a UHT include path, a soft object path, a TPS record
                    b'\x00/Engine\\Source\\Runtime\\CoreUObject\\Public\\UObject\\Class.h\x00'
                    b'\xcf\x00//Engine/EngineMaterials/DefaultCalibrationColor\x00'
                    b'<LicenseFolder>/Engine/Source/ThirdParty/Licenses/Noto_License.txt</LicenseFolder>'
                    b'\x00/Game/UI/Users/PlayerCard/T_Icon.T_Icon\x00/Game/C++/Users/PlayerCard/T_Icon.T_Icon\x00')
        r = scan(clean, deny_hosts=['BUILDHOST01'], deny_users=['jane.doe'], deny_roots=['E:\\Work\\Tree'])
        expect(not r['findings'] and not r['warnings'],
               'a clean stage (virtual and relative paths in UTF-8 and UTF-16, URLs, a scrubbed stub line) has no findings'
               + ('' if not r['findings'] else ': ' + report_text(r)))

        dirty = os.path.join(d, 'dirty')
        os.makedirs(os.path.join(dirty, 'Game', 'Binaries', 'Wasm'))
        open(os.path.join(dirty, 'index.html'), 'w').write('<html></html>')
        fake_key = 'AKIA' + 'ABCDEFGHIJKLMNOP'
        with open(os.path.join(dirty, 'Game', 'Binaries', 'Wasm', 'Game.wasm'), 'wb') as f:
            f.write(b'\x00asm' + b'\x00' * 64 + b'D:/Projects/MyGame/Source/MyGame/Private/Thing.cpp\x00'
                    + b'Z:/UEVFS/Root/Engine/Source/Runtime/Core/Private/Misc.cpp\x00'
                    + fake_key.encode() + b'\x00built on BUILDHOST01\x00')
        open(os.path.join(dirty, 'Game', 'Binaries', 'Wasm', 'Game.js.symbols'), 'w').write('0:main')
        open(os.path.join(dirty, 'Manifest_DebugFiles_Wasm.txt'), 'w').write('x')
        r = scan(dirty, deny_hosts=['BUILDHOST01'], deny_users=[], deny_roots=[])
        found = ' '.join(kinds(r))
        for want in ('AWS access key id', 'absolute project source path', 'host name BUILDHOST01', 'symbol map',
                     "UAT's staged-file manifest"):
            expect(want in found, 'planted ' + want + ' is found')
        expect(any('virtual build path' in w for w in kinds(r, 'warnings'))
               and 'UEVFS' not in ' '.join(' '.join(i['examples']) for i in r['findings']),
               'a Z:/UEVFS path (UBA virtual root) is a warning, not a finding')
        expect(any('NOTICES' in w for w in kinds(r, 'warnings')), 'a missing NOTICES.txt is a warning')

        # 1. UTF-16 (TEXT(__FILE__) on Wasm, where TCHAR is char16_t): every path kind, user and host names, both byte orders
        wasm = 'Game/Binaries/Wasm/Game.wasm'
        cases = [
            ('C:\\Users\\jane\\AppData\\Local\\Temp\\x.txt', 'build-machine path (UTF-16LE)', {}),
            ('/home/jane/build/game.cpp', 'home-folder path (UTF-16LE)', {}),
            ('../../../../Users/Jane.Doe/Downloads/Font.ttf', 'home-folder path (UTF-16LE)', {}),
            ('HOME=/Users/Jane.Doe/Library/x.plist', 'home-folder path (UTF-16LE)', {}),
            ('/Users/Jane.Doe/Library/x.plist', 'home-folder path (UTF-16LE)', {}),
            ('file:///Users/Jane.Doe/Library/x.plist', 'home-folder path (UTF-16LE)', {}),
            ('D:/Projects/MyEngine/trees/x/Engine/Source/Runtime/Core/Public/Misc/AssertionMacros.h',
             'absolute engine source path (UTF-16LE)', {}),
            ('built by jane.doe', 'user name jane.doe (UTF-16LE)', {}),
            ('host BUILDHOST01 ok', 'host name BUILDHOST01 (UTF-16LE)', {}),
            ('//UE5/Release-5.8/Engine/Source/Runtime/Core/Private/Misc.cpp', 'Perforce depot path (UTF-16LE)', {}),
            ('e:\\work\\tree\\Game\\Config\\DefaultGame.ini', 'workspace root E:\\Work\\Tree (UTF-16LE)',
             {'deny_roots': ['E:\\Work\\Tree']}),
        ]
        for i, (text, want, kw) in enumerate(cases):
            r = one(os.path.join(d, 'u16le-%d' % i), wasm, b'\x00asm' + b'\x01' * 7 + u16(text), **kw)
            expect(want in kinds(r), 'UTF-16LE: %s is found as %s' % (text, want))
        r = one(os.path.join(d, 'u16be'), 'Game/Content/Paks/Game-Wasm.ucas',
                b'\x07\x07\x07' + u16('D:\\Tools\\UE_5.8\\Engine\\Source\\Runtime\\Core\\Private\\Misc.cpp', be=True))
        expect('absolute engine source path (UTF-16BE)' in kinds(r), 'UTF-16BE: an engine source path in a .ucas is found')
        r = one(os.path.join(d, 'u16vfs'), wasm, u16('Z:/UEVFS/Root/Engine/Source/Runtime/Core/Private/Misc.cpp'))
        expect(not r['findings'] and any(w.startswith('virtual build path') and w.endswith('(UTF-16LE)') for w in kinds(r, 'warnings')),
               'UTF-16LE: a Z:/UEVFS path is a warning, not a finding')

        # 2. absolute engine and project source paths: both slash styles, any case, a drive or a POSIX root
        cases = [
            ('D:/Projects/MyEngine/trees/x/Engine/Source/Runtime/Core/Public/HAL/Platform.h', 'absolute engine source path'),
            ('D:\\Tools\\UE_5.8_web\\Engine\\Source\\Runtime\\Engine\\Private\\Actor.cpp', 'absolute engine source path'),
            ('f:\\build\\ue\\ENGINE\\PLATFORMS\\Wasm\\Source\\Runtime\\Wasm.cpp', 'absolute engine source path'),
            ('G:/x/Engine/Plugins/Runtime/Foo/Source/Foo/Private/Foo.cpp', 'absolute engine source path'),
            ('/mnt/agent/ws/Engine/Source/Runtime/Core/Private/Misc.cpp', 'absolute engine source path'),
            ('E:\\Games\\Shooter\\Source\\Shooter\\Private\\Gun.cpp', 'absolute project source path'),
            ('e:/games/shooter/plugins/Loot/Source/Loot/Loot.cpp', 'absolute project source path'),
        ]
        for i, (text, want) in enumerate(cases):
            r = one(os.path.join(d, 'abs-%d' % i), 'Game/Content/Paks/Game-Wasm.pak', b'\x00' + text.encode() + b'\x00')
            got = kinds(r)
            expect(got == [want], '%s is found once, as %s%s' % (text, want, '' if got == [want] else ' (got %s)' % got))

        # 3. Dawn/Tint source paths (a WGSL compile error cooked into shader code), in .pak, .ucas, .utoc and the wasm
        tint = ('// stub Global/FPopulateCompositeDepthPS/0:/Engine/Private/PostProcessCompositePrimitives.usf|Main: warning: '
                'WGSL stub: WGSL: Tint failed (-1073740791): D:\\Tools\\dawn\\src\\tint\\lang\\core\\ir\\validator\\'
                'validate.cc:78 internal compiler error:\n')
        for i, name in enumerate(('Game/Content/Paks/pakchunk0-Wasm.pak', 'Game/Content/Paks/Game-Wasm.ucas',
                                  'Game/Content/Paks/Game-Wasm.utoc', wasm)):
            r = one(os.path.join(d, 'tint-%d' % i), name, b'\x00\x01' + tint.encode())
            expect(kinds(r) == ['Dawn/Tint source path'], 'a Tint ICE path in %s is found once, as a Dawn/Tint source path%s'
                   % (name.rsplit('.', 1)[1], '' if kinds(r) == ['Dawn/Tint source path'] else ' (got %s)' % kinds(r)))
        for i, text in enumerate(('/home/ci/dawn/src/tint/lang/wgsl/resolver/resolver.cc:4410 internal compiler error',
                                  'third_party/dawn/src/tint/lang/spirv/reader/parser/parser.cc:120 error')):
            r = one(os.path.join(d, 'tint-x%d' % i), 'Game/Content/Paks/Game-Wasm.ucas', text.encode())
            expect('Dawn/Tint source path' in kinds(r), 'a Dawn/Tint path is found: ' + text.split(' ')[0])
        r = one(os.path.join(d, 'tint-u16'), wasm, u16('C:/src/dawn/src/tint/utils/ice/ice.cc'))
        expect('Dawn/Tint source path (UTF-16LE)' in kinds(r), 'a UTF-16LE Dawn/Tint path is found')

        # 4. deny roots match as paths only: a one-folder root (/workspace) is not the bare word, and no root matches where it
        # only continues a longer path; a real leak is found under any root
        words = (b'\x00Failed to to resolve or create workspace share path \'%ls\'\x00Failed to get list of workspaces from %ls\x00'
                 b'-ZenWorkspaceSharePath=\x00LumenFarFieldTraces workspaces\x00/Script/Workspace.WorkspaceSettings\x00'
                 b'../../../Engine/Plugins/Experimental/Workspace/Source/Workspace/Private/Workspace.cpp\x00'
                 b'https://example.com/workspace/a.js\x00/workspaces/x\x00/workspace-old/x\x00/data/mnt/agent/ws/x\x00'
                 b'Saved/mnt/agent/ws/x\x00C:/mirror/buildfs/share/ws/x\x00D:/Other/Work/Tree/x\x00')
        roots = ['/workspace', '/mnt/agent/ws', 'E:\\Work\\Tree', '\\\\buildfs\\share\\ws']
        r = one(os.path.join(d, 'root-clean'), wasm, b'\x00asm' + words + u16(words.decode()), deny_roots=roots)
        expect(not r['findings'], 'deny roots /workspace, /mnt/agent/ws, E:\\Work\\Tree and \\\\buildfs\\share\\ws do not match '
               'words or longer paths' + ('' if not r['findings'] else ': ' + report_text(r)))
        cases = [
            ('/workspace', '/workspace/Samples/Games/Lyra/Config/DefaultGame.ini'),
            ('/workspace', '/UEVFS/Root;/workspace;'),
            ('/workspace', 'HOME=/workspace/.ue-home'),
            ('/workspace', 'PATH=/usr/bin:/workspace/bin'),
            ('/workspace', 'file:///workspace/Engine/Config/Base.ini'),
            ('/workspace', 'file://localhost/workspace/Config/DefaultGame.ini'),
            ('/workspace', '{"u":"file:\\/\\/LOCALHOST\\/workspace\\/Engine"}'),
            ('/workspace', '{"dir":"\\/workspace\\/Engine"}'),
            ('/workspace', '"/WORKSPACE/Engine"'),
            ('/workspace/', 'see /workspace/x'),
            ('/mnt/agent/ws', 'at /mnt/agent/ws/Game/Config/DefaultGame.ini'),
            ('E:\\Trees\\Lyra', 'file:///e:/trees/lyra/Game/x.ini'),
            ('E:\\Trees\\Lyra', '{"p":"E:\\\\Trees\\\\Lyra\\\\Game"}'),
            ('\\\\buildfs\\share\\ws', '\\\\buildfs\\share\\ws\\Game\\x.ini'),
            ('\\\\buildfs\\share\\ws', 'file://buildfs/share/ws/Game/x.ini'),
            ('\\\\buildfs\\share\\ws', '{"p":"\\\\\\\\buildfs\\\\share\\\\ws"}'),
        ]
        for i, (root, text) in enumerate(cases):
            want = 'workspace root ' + root
            r = one(os.path.join(d, 'root-%d' % i), wasm, b'\x00asm\x00' + text.encode() + b'\x00' + words, deny_roots=[root])
            expect(kinds(r) == [want], 'deny root %s: %s is found%s' % (root, text, '' if kinds(r) == [want] else ' (got %s)' % kinds(r)))
        r = one(os.path.join(d, 'root-u16'), wasm, b'\x00asm' + u16('/workspace/Engine/Config/Base.ini'), deny_roots=['/workspace'])
        expect(kinds(r) == ['workspace root /workspace (UTF-16LE)'], 'deny root /workspace: a UTF-16LE path is found')

        # stock engine content (DroidSansFallback's import path) is a warning
        r = one(os.path.join(d, 'stock'), 'Game/Content/Paks/Game-Wasm.ucas',
                b'\x03K\x00\x00\x00F:\\Perforce\\Releases\\4.24\\Engine\\Content\\Slate\\Fonts\\DroidSansFallback.ttf\x00')
        expect(not r['findings'] and any(w.startswith('stock engine content path') for w in kinds(r, 'warnings')),
               "the stock font's import path (an Epic machine's) is a warning, not a finding")

        # Core's DirectoryTreeTest literals in an EngineTest wasm are warnings; a real path of the same look stays a finding
        fixtures = ('d:/root/Project/Plugins/Plugin1/Content/Dir2/Path2.uasset', 'd:/root1/Project/Plugins/Content',
                    'e:\\root\\Project\\Plugins\\Plugin2\\Content\\Path1.uasset',
                    'd:\\root1\\Project\\Plugins\\Content\\Plugin1\\Dir2\\')
        r = one(os.path.join(d, 'fixture'), wasm, b'\x00asm' + b''.join(u16(s) for s in fixtures))
        expect(not r['findings'] and [(i['kind'], i['count']) for i in r['warnings']]
               == [('engine unit test fixture path (Core DirectoryTreeTest) (UTF-16LE)', len(fixtures))],
               'DirectoryTreeTest fixture paths are a warning, not a finding'
               + ('' if not r['findings'] else ': ' + report_text(r)))
        cases = [
            ('d:\\root\\Project\\Plugins\\Secret\\Source\\Secret\\Private\\Secret.cpp', 'absolute project source path (UTF-16LE)'),
            ('D:\\Perforce\\Dev-Editor\\Engine\\Source\\Runtime\\Core\\Private\\Misc.cpp', 'absolute engine source path (UTF-16LE)'),
            ('D:\\Perforce\\Dev-Editor\\Game\\Config\\DefaultGame.ini', 'build-machine path (UTF-16LE)'),
            ('/home/jdoe/proj/Shooter/Source/Shooter/Private/Gun.cpp', 'absolute project source path (UTF-16LE)'),
        ]
        for i, (text, want) in enumerate(cases):
            r = one(os.path.join(d, 'fixture-%d' % i), wasm, b'\x00asm' + u16(fixtures[0]) + u16(text))
            expect(kinds(r) == [want], 'beside a fixture path, %s is found as %s%s'
                   % (text, want, '' if kinds(r) == [want] else ' (got %s)' % kinds(r)))

        # a Google API key is a whole token: found in text, js and json (and a shader archive), not inside an encoded run
        gkey = 'AIza' + 'SyD4n7Xq2LmP9vR3kT8wZ1bC6hJ0fE5gY_a'
        archive = 'Game/Content/ShaderArchive-Global-SF_WEBGPU_SM5-SF_WEBGPU_SM5.ushaderbytecode'
        run = b'kQ9+bW3/zR7x' * 40
        r = one(os.path.join(d, 'key-run'), archive, b'\x11SHDR' + run + b'AIza' + b'k3_Qx-9TbZr0mW2yLpH7vN4cJ8sD1fGeUoA5i' + run)
        expect(not r['findings'], 'a chance AIza match inside an encoded shader run is not a key'
               + ('' if not r['findings'] else ': ' + report_text(r)))
        keys = (('config.json', '{"apiKey":"%s"}' % gkey), ('Game/Binaries/Wasm/Game.js', 'var k="%s";' % gkey),
                ('notes.txt', 'maps key=%s\n' % gkey), (archive, '\x00%s\x00' % gkey))
        for i, (name, data) in enumerate(keys):
            r = one(os.path.join(d, 'key-%d' % i), name, data.encode())
            expect(kinds(r) == ['Google API key'], 'a Google API key in %s is found' % name.rsplit('/', 1)[-1])
        # the boundary is letters and digits only: '/', '_' and '-' beside a key do not hide it
        for i, data in enumerate(('https://host/keys/%s' % gkey, 'GOOGLE_API_KEY_%s' % gkey, '%s/next' % gkey)):
            r = one(os.path.join(d, 'key-edge-%d' % i), 'notes.txt', data.encode())
            expect(kinds(r) == ['Google API key'], 'a Google API key is found in %s' % data.replace(gkey, '<key>'))
        # known limit: a letter or digit right before the key, as in a URL-encoded '=', hides it
        r = one(os.path.join(d, 'key-edge-enc'), 'notes.txt', ('key%%3D%s' % gkey).encode())
        expect(not r['findings'], 'a key right after %3D is not found (a letter or digit before it)')

        # chunked reading: a path across a chunk boundary is found once
        global CHUNK
        saved, CHUNK = CHUNK, 1 << 16
        try:
            pad = b'\x00' * ((1 << 16) - 20)
            r = one(os.path.join(d, 'chunk'), 'Game/Content/Paks/Game-Wasm.ucas',
                    pad + b'D:\\Tools\\dawn\\src\\tint\\api\\tint.cc\x00' + pad + pad + u16('C:/Users/jane/x.cpp'))
            got = sorted((i['kind'], i['count']) for i in r['findings'])
            want = [('Dawn/Tint source path', 1), ('build-machine path (UTF-16LE)', 1)]
            expect(got == want, 'paths across chunk boundaries are found once each' + ('' if got == want else ' (got %s)' % got))
        finally:
            CHUNK = saved
        # Loose shader libraries and loose cooked files are scanned; a stage served only as .br too
        leak = b'\x00D:/Projects/Game/Engine/Source/Runtime/Core/Private/Misc.cpp\x00'
        for name in ('Game/Content/ShaderArchive-Global-SF_WEBGPU_SM5-SF_WEBGPU_SM5.ushaderbytecode',
                     'Game/Content/Maps/Start.uexp', 'Game/Content/Maps/Start.uasset'):
            r = one(os.path.join(d, 'loose-' + name.rsplit('.', 1)[1]), name, leak)
            expect(any('absolute engine source path' in k for k in kinds(r)), 'a loose %s is scanned' % name.rsplit('.', 1)[1])
        r = one(os.path.join(d, 'image'), 'Game/Content/Splash.png', leak)
        expect(not r['findings'], 'images are not scanned')
        try:
            import brotli
            r = one(os.path.join(d, 'br-only'), 'Game/Binaries/Wasm/Game.wasm.br', brotli.compress(b'\x00asm' + leak))
            expect(any('absolute engine source path' in k for k in kinds(r)), 'a file served only as .br is scanned decompressed')
            r = one(os.path.join(d, 'br-pair'), 'Game/Binaries/Wasm/Game.wasm.br', brotli.compress(b'\x00asm' + leak))
            open(os.path.join(d, 'br-pair', 'Game/Binaries/Wasm/Game.wasm'), 'wb').write(b'\x00asm')
            expect(not scan(os.path.join(d, 'br-pair'), deny_hosts=[], deny_users=[], deny_roots=[])['findings'],
                   'a .br beside its uncompressed file is not scanned twice')
            # ISEC-11867: a .br that inflates past the limit is a finding, inflated no further
            global MAX_INFLATE
            saved, MAX_INFLATE = MAX_INFLATE, 1 << 20
            try:
                r = one(os.path.join(d, 'br-bomb'), 'Game/Content/Big.pak.br', brotli.compress(b'\x00' * (8 << 20), quality=1))
                expect(any('inflates past' in k for k in kinds(r)), 'ISEC-11867: a .br that inflates past MAX_INFLATE is a finding, not inflated whole')
            finally:
                MAX_INFLATE = saved
            whole = brotli.compress(b'\x00asm' + b'\x01' * 4096)
            for name, data in (('br-empty', b''), ('br-cut', whole[:len(whole) // 2])):
                r = one(os.path.join(d, name), 'Game/Binaries/Wasm/Game.wasm.br', data)
                expect(any('not valid Brotli' in k for k in kinds(r)), f'an {name[3:]} .br-only file is a finding (incomplete stream)')
            for name in ('Game/Binaries/Wasm/Game.wasm.psym.br', 'Build.version.br'):
                r = one(os.path.join(d, 'brdebug-' + name.split('/')[-1]), name, brotli.compress(b'{}'))
                expect(any('debug file' in k for k in kinds(r)), '%s (served only compressed) is a debug file finding' % name)
        except ImportError:
            print('skip .br cases (no brotli module)')
        # ISEC-11867: a link is a finding and is not followed; a secret is never printed whole; .psym and Build.version
        outside = os.path.join(d, 'outside.txt')
        open(outside, 'w').write('k = "AKIA' + 'QWERTYUIOPASDFGH"')
        os.makedirs(os.path.join(d, 'linked'))
        open(os.path.join(d, 'linked', 'NOTICES.txt'), 'w').write('third-party notices')
        try:
            os.symlink(outside, os.path.join(d, 'linked', 'Game.js'))
        except OSError as e:   # Windows without Developer Mode or the symbolic-link privilege
            print(f'skip the symbolic link case (cannot make one here: {e.strerror})')
        else:
            r = scan(os.path.join(d, 'linked'), deny_hosts=[], deny_users=[], deny_roots=[])
            expect(any('symbolic link' in k for k in kinds(r)) and not any('AWS' in k for k in kinds(r)),
                   'ISEC-11867: a linked file is a finding and its target is not scanned as the stage\'s')
        try:
            import _winapi
        except ImportError:
            _winapi = None
        if _winapi:   # a junction needs no privilege, and os.path.islink does not report it
            target = os.path.join(d, 'junction-target')
            os.makedirs(target)
            open(os.path.join(target, 'Game.js'), 'w').write('k = "AKIA' + 'QWERTYUIOPASDFGH"')
            stage = os.path.join(d, 'junctioned')
            os.makedirs(stage)
            open(os.path.join(stage, 'NOTICES.txt'), 'w').write('third-party notices')
            _winapi.CreateJunction(target, os.path.join(stage, 'Game'))
            r = scan(stage, deny_hosts=[], deny_users=[], deny_roots=[])
            expect(any('symbolic link' in k for k in kinds(r)) and not any('AWS' in k for k in kinds(r)),
                   'a Windows junction is a link finding and is not entered')
        r = one(os.path.join(d, 'path-secret'), 'Game/Binaries/Wasm/Game.js', b'\x00C:/Projects/Game/AKIA' + b'ABCDEFGHIJKLMNOP/x.cpp\x00')
        ex = [e for i in r['findings'] for e in i['examples']]
        expect(ex and not any('ABCDEFGHIJKLMNOP' in e for e in ex), 'a secret inside another finding\'s example (a path) is masked too: %s' % ex)
        r = one(os.path.join(d, 'secret'), 'Game/Binaries/Wasm/Game.js', b'k = "AKIA' + b'QWERTYUIOPASDFGH"')
        ex = [e for i in r['findings'] for e in i['examples']]
        expect(ex == ['AKIA... (20 characters)'], 'ISEC-11867: a secret is reported by its first four characters and length: %s' % ex)
        for name in ('Game/Binaries/Wasm/Game.wasm.psym', 'Build.version'):
            r = one(os.path.join(d, 'debug-' + name.rsplit('.', 1)[1]), name, b'{}')
            expect(any('debug file' in k for k in kinds(r)), 'ISEC-11867: %s is a debug file finding' % name)
    print('all passed' if ok else 'FAILED')
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('stage', nargs='?')
    ap.add_argument('--json')
    ap.add_argument('--deny-host', action='append', default=[], help='regex of an internal host or machine name (repeatable)')
    ap.add_argument('--deny-user', action='append', default=[], help='a user name (repeatable; this machine\'s by default)')
    ap.add_argument('--deny-root', action='append', default=[], help='a workspace root path (repeatable; this engine tree '
                    'and P4ROOT by default)')
    ap.add_argument('--allow', action='append', default=[], help='regex of a match to accept (repeatable)')
    ap.add_argument('--self-test', action='store_true')
    a = ap.parse_args()
    if a.self_test:
        return self_test()
    if not a.stage or not os.path.isdir(a.stage):
        ap.print_usage()
        return 2
    r = scan(a.stage, deny_hosts=sorted(default_hosts()) + a.deny_host, allow=a.allow,
             deny_users=default_users() + a.deny_user, deny_roots=default_roots() + a.deny_root)
    print(report_text(r))
    if a.json:
        with open(a.json, 'w', encoding='utf-8', newline='\n') as f:
            json.dump(r, f, indent=1)
    return 1 if r['findings'] else 0


if __name__ == '__main__':
    sys.exit(main())
