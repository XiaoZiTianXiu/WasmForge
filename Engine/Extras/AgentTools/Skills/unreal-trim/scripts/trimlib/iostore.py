"""IoStore reader: .utoc headers (TOC versions 8-11), chunk sizes, the directory index, chunk payloads (no compression,
Zlib, or Oodle through the engine's own oo2core library), container headers (hard imports per package) and the main
export class of a package from its export map.

Never needs encryption keys: for an encrypted container only chunk ids and stored sizes are reported.
"""
import ctypes
import glob
import os
import struct
import zlib

from . import common

CHUNK_TYPES = {0: 'Invalid', 1: 'ExportBundleData', 2: 'BulkData', 3: 'OptionalBulkData', 4: 'MemoryMappedBulkData',
               5: 'ScriptObjects', 6: 'ContainerHeader', 7: 'ExternalFile', 8: 'ShaderCodeLibrary', 9: 'ShaderCode',
               10: 'PackageStoreEntry', 11: 'DerivedData', 12: 'EditorDerivedData', 13: 'PackageResource'}
PKG_TYPES = {1: 'export', 2: 'bulk', 3: 'optbulk', 4: 'mmbulk'}
SHADER_TYPES = (8, 9)
F_COMPRESSED, F_ENCRYPTED, F_SIGNED, F_INDEXED, F_ONDEMAND, F_PATCH = 1, 2, 4, 8, 16, 32
_HDR = struct.Struct('<16sBBHIIIIIIIIIQ16sBBHIQIIII32s')
NULL_INDEX = 0xFFFFFFFFFFFFFFFF


class Toc:
    def __init__(self, path, read_index=True):
        self.path = path
        with open(path, 'rb') as f:
            data = f.read()
        h = _HDR.unpack_from(data, 0)
        (magic, self.version, _, _, self.header_size, self.entry_count, self.block_count, block_entry_size,
         self.method_count, self.method_len, self.block_size, self.dir_index_size, self.partition_count,
         self.container_id, self.key_guid, self.flags, self.enc_method, _, seeds, self.partition_size,
         no_hash, _src_hash, iv_count, _, _) = h
        if magic != b'-==--==--==--==-':
            raise ValueError(path + ': not a .utoc')
        if block_entry_size != 12:
            raise ValueError(path + ': unknown compression block entry size %d' % block_entry_size)
        p = self.header_size
        n = self.entry_count
        self.chunk_ids = [data[p + 12 * i:p + 12 * i + 12] for i in range(n)]
        p += 12 * n
        self.offlen = []
        for i in range(n):
            b = data[p + 10 * i:p + 10 * i + 10]
            self.offlen.append((int.from_bytes(b[0:5], 'big'), int.from_bytes(b[5:10], 'big')))
        p += 10 * n
        p += 4 * seeds + 4 * no_hash
        self.blocks = []
        for i in range(self.block_count):
            raw = data[p + 12 * i:p + 12 * i + 12]
            self.blocks.append((int.from_bytes(raw[0:5], 'little'), int.from_bytes(raw[5:8], 'little'),
                                int.from_bytes(raw[8:11], 'little'), raw[11]))
        p += 12 * self.block_count
        p += 12 * iv_count  # zero in TOC versions that have no such field
        self.methods = ['None'] + [data[p + self.method_len * i:p + self.method_len * (i + 1)].split(b'\0')[0].decode()
                                   for i in range(self.method_count)]
        p += self.method_len * self.method_count
        if self.flags & F_SIGNED:
            hs = struct.unpack_from('<i', data, p)[0]
            p += 4 + 2 * hs + 20 * self.block_count
        if self.flags & F_PATCH:
            p += n
        self.files = None
        if self.flags & F_INDEXED and self.dir_index_size:
            di = data[p:p + self.dir_index_size]
            if read_index and not self.encrypted:
                self.files = _parse_dir_index(di)
            p += self.dir_index_size

    @property
    def encrypted(self):
        return bool(self.flags & F_ENCRYPTED)

    def chunk_type(self, i):
        return self.chunk_ids[i][11]

    def package_id(self, i):
        return int.from_bytes(self.chunk_ids[i][0:8], 'little')

    def stored_size(self, i):
        """Bytes the chunk occupies in the .ucas: the sum of its compression blocks."""
        off, ln = self.offlen[i]
        if not ln:
            return 0
        bs = self.block_size
        return sum(self.blocks[b][1] for b in range(off // bs, (off + ln - 1) // bs + 1))

    def ucas_files(self):
        base = self.path[:-5]
        return [f for f in [base + '.ucas'] + sorted(glob.glob(base + '_s*.ucas')) if os.path.exists(f)]


def _fstring(b, p):
    n = struct.unpack_from('<i', b, p)[0]
    p += 4
    if n == 0:
        return '', p
    if n < 0:
        return b[p:p - 2 * n].decode('utf-16-le').rstrip('\0'), p - 2 * n
    return b[p:p + n].decode('latin-1').rstrip('\0'), p + n


def _parse_dir_index(b):
    p = 0
    mount, p = _fstring(b, p)
    nd = struct.unpack_from('<i', b, p)[0]
    p += 4
    dirs = [struct.unpack_from('<IIII', b, p + 16 * i) for i in range(nd)]
    p += 16 * nd
    nf = struct.unpack_from('<i', b, p)[0]
    p += 4
    files = [struct.unpack_from('<III', b, p + 12 * i) for i in range(nf)]
    p += 12 * nf
    ns = struct.unpack_from('<i', b, p)[0]
    p += 4
    strings = []
    for _ in range(ns):
        s, p = _fstring(b, p)
        strings.append(s)
    out = {}
    none = 0xFFFFFFFF
    stack = [(0, mount)] if nd else []
    while stack:
        d, prefix = stack.pop()
        while d != none:
            name, child, sib, ff = dirs[d]
            path = prefix + (strings[name] + '/' if name != none else '')
            f = ff
            while f != none:
                fn, nxt, ud = files[f]
                out[ud] = path + strings[fn]
                f = nxt
            if child != none:
                stack.append((child, path))
            d = sib
    return out


# ------------------------------------------------------------------------------------------------------- decompression

_OODLE = None


def _oodle():
    global _OODLE
    if _OODLE is None:
        cands = []
        e = common.engine_dir()
        if e:
            cands += glob.glob(os.path.join(e, 'Binaries', 'DotNET', '*', 'runtimes', 'win-x64', 'native', 'oo2core*.dll'))
            cands += glob.glob(os.path.join(e, 'Binaries', 'Win64', 'oo2core*.dll'))
            sdks = os.path.join(e, 'Source', 'Runtime', 'OodleDataCompression', 'Sdks', '*', 'lib')
            cands += glob.glob(os.path.join(sdks, 'Linux', 'liboo2corelinux64.so*'))
            cands += glob.glob(os.path.join(sdks, 'LinuxArm64', 'liboo2corelinuxarm64.so*'))
            cands += glob.glob(os.path.join(sdks, 'Mac', 'liboo2coremac64.*.dylib'))
            cands += glob.glob(os.path.join(e, 'Binaries', 'DotNET', '*', 'runtimes', '*64', 'native', 'liboo2core.*'))
        cands += [os.path.abspath(os.environ['TRIM_OODLE_DLL'])] if os.environ.get('TRIM_OODLE_DLL') else []
        for c in cands:
            if c and os.path.exists(c):
                try:
                    lib = ctypes.WinDLL(c) if os.name == 'nt' else ctypes.CDLL(c)
                except OSError:
                    continue  # another platform's library, e.g. a Windows DLL found on Linux
                f = lib.OodleLZ_Decompress
                f.restype = ctypes.c_int64
                f.argtypes = [ctypes.c_void_p, ctypes.c_int64, ctypes.c_void_p, ctypes.c_int64, ctypes.c_int,
                              ctypes.c_int, ctypes.c_int, ctypes.c_void_p, ctypes.c_int64, ctypes.c_void_p,
                              ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int64, ctypes.c_int]
                _OODLE = lib
                break
        else:
            raise RuntimeError('no oo2core library found (set TRIM_OODLE_DLL to oo2core*.dll, liboo2corelinux64.so.* or '
                               'liboo2coremac64.*.dylib)')
    return _OODLE


def decompress(raw, usize, method):
    if method == 'None':
        return raw[:usize]
    if method == 'Zlib':
        return zlib.decompress(raw)[:usize]
    if method == 'Oodle':
        dst = ctypes.create_string_buffer(usize)
        n = _oodle().OodleLZ_Decompress(raw, len(raw), dst, usize, 1, 0, 0, None, 0, None, None, None, 0, 3)
        if n != usize:
            raise ValueError('oodle decode failed')
        return dst.raw
    if method == 'Gzip':
        return zlib.decompress(raw, 16 + zlib.MAX_WBITS)[:usize]
    raise ValueError('compression method ' + method)


class Reader:
    """Reads chunk payloads (whole, or only the first bytes), keeping the .ucas files open."""

    def __init__(self, toc):
        self.toc = toc
        self.base = toc.path[:-5]
        self.fh = {}

    def read(self, i, nbytes=None):
        t = self.toc
        off, ln = t.offlen[i]
        if nbytes is None:
            nbytes = ln
        bs = t.block_size
        first = off // bs
        last = min((off + ln - 1) // bs, (off + nbytes - 1) // bs)
        out = bytearray()
        for bi in range(first, last + 1):
            boff, csize, usize, meth = t.blocks[bi]
            part = boff // t.partition_size if t.partition_count > 1 else 0
            fn = self.base + ('.ucas' if part == 0 else '_s%d.ucas' % part)
            fh = self.fh.get(fn) or self.fh.setdefault(fn, open(fn, 'rb'))
            fh.seek(boff % t.partition_size if t.partition_count > 1 else boff)
            out += decompress(fh.read(csize), usize, t.methods[meth])
        s = off - first * bs
        return bytes(out[s:s + min(ln, nbytes)])

    def close(self):
        for f in self.fh.values():
            f.close()
        self.fh = {}


# ------------------------------------------------------------------------------------------------------- package data

def name_batch(b, p):
    n, _nsb = struct.unpack_from('<II', b, p)
    p += 8
    if n == 0:
        return [], p
    p += 8  # hash version
    d0 = p
    p += 8 * n
    hdr = b[p:p + 2 * n]
    p += 2 * n
    names = []
    for i in range(n):
        h0, h1 = hdr[2 * i], hdr[2 * i + 1]
        ln = ((h0 & 0x7f) << 8) + h1
        if h0 & 0x80:
            if (p - d0) & 1:
                p += 1
            names.append(b[p:p + 2 * ln].decode('utf-16-le', 'replace'))
            p += 2 * ln
        else:
            names.append(b[p:p + ln].decode('latin-1'))
            p += ln
    return names, p


def script_objects(paks_dir):
    """global.utoc's ScriptObjects chunk -> {global index: object name} (script classes, structs, CDOs)."""
    path = os.path.join(paks_dir, 'global.utoc')
    if not os.path.exists(path):
        return {}
    try:
        g = Toc(path)
        rd = Reader(g)
    except (struct.error, ValueError, IndexError, OSError):
        return {}  # no readable global container: classes stay unresolved instead of ending the report
    try:
        for i in range(g.entry_count):
            if g.chunk_type(i) == 5:
                b = rd.read(i)
                names, p = name_batch(b, 0)
                cnt = struct.unpack_from('<i', b, p)[0]
                p += 4
                out = {}
                for k in range(cnt):
                    ni, nn, gi, _oi, _ci = struct.unpack_from('<IIQQQ', b, p + 32 * k)
                    out[gi] = names[ni & 0x3fffffff] + ('' if nn == 0 else '_%d' % (nn - 1))
                return out
    except (struct.error, ValueError, IndexError):
        return {}  # a near-empty or unexpected ScriptObjects chunk (Wasm Shipping stages): not parsed
    finally:
        rd.close()
    return {}


def main_export_class(rd, i, short, script):
    """Class name of a package's main export (the top-level export named like the package, else the first top-level
    export that is not a CDO): script classes by name, blueprint classes as 'BP:<class package>'."""
    h = rd.read(i, 65536)
    (hv, hsize, _nmi, _nmn, _flags, _u, _iph, _imo, emo, _ebo, _dbh, _dbe, ipn) = struct.unpack_from('<IIIIIIiiiiiii', h, 0)
    if hsize > len(h):
        h = rd.read(i, hsize)
    q = 52
    if hv:
        q += 16
        nc = struct.unpack_from('<i', h, q)[0]
        q += 4 + 20 * nc
    cim, _cem = struct.unpack_from('<ii', h, q)
    q += 8
    pn, q = name_batch(h, q)
    nexp = (cim - emo) // 72
    best = None
    for e in range(nexp):
        (_so, _ss, oni, _onn, outer, ci) = struct.unpack_from('<QQIIQQ', h, emo + 72 * e)
        en = pn[oni & 0x3fffffff] if (oni & 0x3fffffff) < len(pn) else ''
        if outer == NULL_INDEX:
            if en == short:
                best = ci
                break
            if best is None and not en.startswith('Default__'):
                best = ci
    if best is None:
        return None
    ty = best >> 62
    if ty == 1:
        return script.get(best, '?script')
    if ty == 2:
        try:
            names, _ = name_batch(h, ipn)
            return 'BP:' + names[(best & ((1 << 62) - 1)) >> 32]
        except Exception:
            return 'BP:?'
    return None


class ContainerHeaderError(Exception):
    pass


def container_header(rd, toc):
    """The container's header chunk -> (package ids, {package id: [hard-imported package ids]}).
    Raises ContainerHeaderError when the header is missing or cannot be parsed (never an empty, plausible graph)."""
    for i in range(toc.entry_count):
        if toc.chunk_type(i) == 6:
            b = rd.read(i)
            try:
                return _parse_container_header(b)
            except Exception as e:
                raise ContainerHeaderError('%s: container header not parsed (%s)' % (os.path.basename(toc.path), e))
    raise ContainerHeaderError('%s: no container header chunk' % os.path.basename(toc.path))


def _parse_container_header(b):
    p = 0
    sig, _ver = struct.unpack_from('<II', b, p)
    if sig != 0x496f436e:
        raise ValueError('container header signature')
    p += 8 + 8  # signature, version, container id
    n = struct.unpack_from('<i', b, p)[0]
    p += 4
    ids = struct.unpack_from('<%dQ' % n, b, p)
    p += 8 * n
    ne = struct.unpack_from('<i', b, p)[0]
    p += 4
    se = b[p:p + ne]
    imports = {}
    for k, pid in enumerate(ids):
        e = 16 * k
        inum, ioff, _snum, _soff = struct.unpack_from('<IIII', se, e)
        imports[pid] = list(struct.unpack_from('<%dQ' % inum, se, e + ioff)) if inum else []
    return list(ids), imports


def package_name(path):
    """Mounted file path of a package chunk -> /Mount/Path package name."""
    import re
    p = re.sub(r'^(\.\./)+', '', path)
    p = re.sub(r'\.(uasset|umap|ubulk|uptnl|m\.ubulk|o\.ubulk|uexp)$', '', p)
    m = re.match(r'(?:[^/]+)/(?:Plugins|Restricted/[^/]+/Plugins|Platforms/[^/]+/Plugins)/(?:.*/)?([^/]+)/Content/(.*)$', p)
    if m:
        return '/%s/%s' % (m.group(1), m.group(2))
    m = re.match(r'Engine/Content/(.*)$', p)
    if m:
        return '/Engine/' + m.group(1)
    m = re.match(r'[^/]+/Content/(.*)$', p)
    if m:
        return '/Game/' + m.group(1)
    return '?' + p
