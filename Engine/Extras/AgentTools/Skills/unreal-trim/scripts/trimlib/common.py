"""Common helpers: engine discovery, units, Brotli, report metadata."""
import datetime
import json
import os
import socket
import subprocess

MB = 1e6  # MB = 10^6 bytes everywhere in these reports


def mb(x, digits=2):
    return ('%.' + str(digits) + 'f') % (x / MB)


def engine_dir(start=None):
    """The `Engine` folder this script belongs to (walks up from the script), or None when the scripts were copied out."""
    p = os.path.abspath(start or os.path.dirname(__file__))
    while True:
        if os.path.basename(p) == 'Engine' and os.path.isdir(os.path.join(p, 'Source')):
            return p
        q = os.path.dirname(p)
        if q == p:
            return None
        p = q


def engine_file(*rel):
    e = engine_dir()
    return os.path.join(e, *rel) if e else None


try:
    import brotli as _brotli  # optional (never a new engine dependency)
except ImportError:  # pragma: no cover
    _brotli = None


def have_brotli():
    return _brotli is not None


def brotli_len(data, quality=11, lgwin=24):
    """Compressed size at the web yardstick (quality 11, 24-bit window), or None without the module."""
    if _brotli is None:
        return None
    return len(_brotli.compress(data, quality=quality, lgwin=lgwin))


def brotli_stream_len(chunks, quality=11, lgwin=24):
    """Compressed size of a stream of byte chunks without holding it in memory, or None without the module."""
    if _brotli is None:
        return None
    c = _brotli.Compressor(quality=quality, lgwin=lgwin)
    n = 0
    for b in chunks:
        n += len(c.process(b))
    n += len(c.finish())
    return n


def utc_now():
    return datetime.datetime.now(datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ')


def git_commit(path):
    """Commit of the git checkout holding `path` (None outside git)."""
    d = path if os.path.isdir(path) else os.path.dirname(path)
    try:
        out = subprocess.run(['git', '-C', d, 'rev-parse', '--short=10', 'HEAD'], capture_output=True, text=True,
                             timeout=30)
        return out.stdout.strip() or None
    except Exception:
        return None


def meta(tool, **extra):
    m = {'tool': tool, 'utc': utc_now(), 'machine': socket.gethostname(), 'units': 'MB = 10^6 bytes'}
    m.update(extra)
    return m


def write_json(path, obj):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        json.dump(obj, f, indent=1)


def write_text(path, text):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)


def md_table(header, rows, align=None):
    """A Markdown table; `align` is a string of 'l'/'r' per column."""
    align = align or 'l' * len(header)
    out = ['| ' + ' | '.join(header) + ' |',
           '|' + '|'.join('---:' if a == 'r' else '---' for a in align) + '|']
    for r in rows:
        out.append('| ' + ' | '.join(str(c) for c in r) + ' |')
    return out
