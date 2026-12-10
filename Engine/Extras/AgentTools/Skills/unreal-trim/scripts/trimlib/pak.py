""".pak reader (pak versions 8-11, unencrypted index): entries with stored and uncompressed sizes.

The pak footer (FPakInfo) is at the end of the file; version 10+ indexes store entries encoded and names in a full
directory index. With an encrypted index this returns None: use the staging response files (PakList_*.txt) instead.
"""
import struct

PAK_MAGIC = 0x5A6F12E1


def _fstring(b, p):
    n = struct.unpack_from('<i', b, p)[0]
    p += 4
    if n == 0:
        return '', p
    if n < 0:
        return b[p:p - 2 * n].decode('utf-16-le').rstrip('\0'), p - 2 * n
    return b[p:p + n].decode('utf-8', 'replace').rstrip('\0'), p + n


def read_footer(f, size):
    # v8+: guid(16) encrypted(1) magic(4) version(4) offset(8) size(8) hash(20) [frozen(1) v9] methods(5 * 32)
    for footer_len in (221, 222, 189):
        if size < footer_len:
            continue
        f.seek(size - footer_len)
        b = f.read(footer_len)
        enc = b[16]
        magic, ver, ioff, isize = struct.unpack_from('<IIqq', b, 17)
        if magic == PAK_MAGIC:
            methods = []
            mstart = 17 + 4 + 4 + 8 + 8 + 20 + (1 if footer_len == 222 else 0)
            for k in range((footer_len - mstart) // 32):
                m = b[mstart + 32 * k:mstart + 32 * (k + 1)].split(b'\0')[0].decode('latin-1')
                if m:
                    methods.append(m)
            return {'version': ver, 'encrypted_index': bool(enc), 'index_offset': ioff, 'index_size': isize,
                    'methods': ['None'] + methods, 'footer_len': footer_len}
    return None


def _decode_entry(b, p):
    v = struct.unpack_from('<I', b, p)[0]
    p += 4
    method = (v >> 23) & 0x3f
    if v & (1 << 31):
        off = struct.unpack_from('<I', b, p)[0]
        p += 4
    else:
        off = struct.unpack_from('<Q', b, p)[0]
        p += 8
    if v & (1 << 30):
        usize = struct.unpack_from('<I', b, p)[0]
        p += 4
    else:
        usize = struct.unpack_from('<Q', b, p)[0]
        p += 8
    if method:
        if v & (1 << 29):
            size = struct.unpack_from('<I', b, p)[0]
            p += 4
        else:
            size = struct.unpack_from('<Q', b, p)[0]
            p += 8
    else:
        size = usize
    encrypted = bool(v & (1 << 22))
    nblocks = (v >> 6) & 0xffff
    if nblocks > 0 and (encrypted or nblocks != 1):
        p += 4 * nblocks
    return {'offset': off, 'size': size, 'usize': usize, 'method': method, 'encrypted': encrypted}, p


def read_pak(path):
    """-> {'version', 'mount', 'entries': [{'path', 'size' (stored), 'usize', 'method'}], 'index_bytes'} or None."""
    import os
    size = os.path.getsize(path)
    with open(path, 'rb') as f:
        info = read_footer(f, size)
        if not info:
            return None
        if info['encrypted_index'] or info['version'] < 10:
            info['entries'] = None
            return info
        f.seek(info['index_offset'])
        idx = f.read(info['index_size'])
        p = 0
        mount, p = _fstring(idx, p)
        _n = struct.unpack_from('<i', idx, p)[0]
        p += 4
        p += 8  # path hash seed
        has_phi = struct.unpack_from('<i', idx, p)[0]
        p += 4
        if has_phi:
            p += 8 + 8 + 20
        has_fdi = struct.unpack_from('<i', idx, p)[0]
        p += 4
        fdi_off = fdi_size = None
        if has_fdi:
            fdi_off, fdi_size = struct.unpack_from('<qq', idx, p)
            p += 8 + 8 + 20
        enc_len = struct.unpack_from('<i', idx, p)[0]
        p += 4
        encoded = idx[p:p + enc_len]
        p += enc_len
        n_plain = struct.unpack_from('<i', idx, p)[0]
        if n_plain:
            info['note'] = '%d non-encoded entries not decoded' % n_plain
        entries = []
        if fdi_off is not None:
            f.seek(fdi_off)
            d = f.read(fdi_size)
            q = 0
            ndirs = struct.unpack_from('<i', d, q)[0]
            q += 4
            for _ in range(ndirs):
                dname, q = _fstring(d, q)
                nfiles = struct.unpack_from('<i', d, q)[0]
                q += 4
                for _ in range(nfiles):
                    fname, q = _fstring(d, q)
                    loc = struct.unpack_from('<i', d, q)[0]
                    q += 4
                    if loc >= 0:
                        e, _ = _decode_entry(encoded, loc)
                        e['path'] = mount + dname + fname
                        entries.append(e)
        info['mount'] = mount
        info['entries'] = entries
        info['index_bytes'] = info['index_size'] + (fdi_size or 0)
        return info
