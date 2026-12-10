"""WebAssembly binary reader: sections, function bodies, names; wasm-ld map files; emscripten symbol maps."""
import re

SECTION_NAMES = {0: 'custom', 1: 'type', 2: 'import', 3: 'function', 4: 'table', 5: 'memory', 6: 'global', 7: 'export',
                 8: 'start', 9: 'elem', 10: 'code', 11: 'data', 12: 'datacount', 13: 'tag'}


def leb(b, p):
    r = s = 0
    while True:
        x = b[p]
        p += 1
        r |= (x & 0x7f) << s
        s += 7
        if not x & 0x80:
            return r, p


class Wasm:
    """Sections of a wasm file; `bodies` = [(function index, body bytes incl. its size prefix)] for defined functions."""

    def __init__(self, path, read_bodies=True):
        self.path = path
        with open(path, 'rb') as f:
            self.data = data = f.read()
        if data[:4] != b'\0asm':
            raise ValueError(path + ': not a wasm file')
        self.sections = []  # (id, name, offset of payload, size)
        p = 8
        while p < len(data):
            sid = data[p]
            p += 1
            n, p = leb(data, p)
            name = SECTION_NAMES.get(sid, str(sid))
            if sid == 0:
                ln, q = leb(data, p)
                name = 'custom:' + data[q:q + ln].decode('utf-8', 'replace')
            self.sections.append((sid, name, p, n))
            p += n
        self.imported_functions = self._count_imported_functions()
        self.bodies = []
        if read_bodies:
            self._read_bodies()
        self.names = self._read_name_section()

    def section(self, sid):
        for s in self.sections:
            if s[0] == sid:
                return s
        return None

    def section_bytes(self, sid):
        s = self.section(sid)
        return self.data[s[2]:s[2] + s[3]] if s else b''

    def _count_imported_functions(self):
        s = self.section(2)
        if not s:
            return 0
        b, p = self.data, s[2]
        n, p = leb(b, p)
        funcs = 0
        for _ in range(n):
            ln, p = leb(b, p)
            p += ln
            ln, p = leb(b, p)
            p += ln
            kind = b[p]
            p += 1
            if kind == 0:  # function: type index
                _, p = leb(b, p)
                funcs += 1
            elif kind == 1:  # table: reftype + limits
                p += 1
                flags, p = leb(b, p)
                _, p = leb(b, p)
                if flags & 1:
                    _, p = leb(b, p)
            elif kind == 2:  # memory: limits
                flags, p = leb(b, p)
                _, p = leb(b, p)
                if flags & 1:
                    _, p = leb(b, p)
            elif kind == 3:  # global: valtype + mut
                p += 2
            elif kind == 4:  # tag
                p += 1
                _, p = leb(b, p)
        return funcs

    def _read_bodies(self):
        s = self.section(10)
        if not s:
            return
        b, p = self.data, s[2]
        n, p = leb(b, p)
        idx = self.imported_functions
        for _ in range(n):
            start = p
            size, p = leb(b, p)
            p += size
            self.bodies.append((idx, p - start))
            idx += 1

    def _read_name_section(self):
        for sid, name, off, n in self.sections:
            if name == 'custom:name':
                b = self.data
                ln, p = leb(b, off)
                p += ln
                end = off + n
                while p < end:
                    sub = b[p]
                    p += 1
                    size, p = leb(b, p)
                    if sub == 1:
                        q = p
                        cnt, q = leb(b, q)
                        out = {}
                        for _ in range(cnt):
                            i, q = leb(b, q)
                            sl, q = leb(b, q)
                            out[i] = b[q:q + sl].decode('utf-8', 'replace')
                            q += sl
                        return out
                    p += size
        return {}


def read_symbol_map(path):
    """emscripten --emit-symbol-map output (`<index>:<name>` per line) -> {index: name}."""
    out = {}
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            i, _, name = line.rstrip('\n').partition(':')
            if i.isdigit():
                out[int(i)] = name
    return out


_MAP_LINE = re.compile(r'^\s*([0-9a-fA-F]+|-)\s+([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s(\s*)(.*)$')
_CHUNK = re.compile(r'^(.*?(?:\.o|\.obj|\.bc|\.a\([^)]*\)|<[^>]*>)):\((.*)\)$')


def read_link_map(path):
    """wasm-ld `-Map=<file>` output -> list of (output section, sub-section, input file, chunk name, size).

    Output sections have no address (`-  off size CODE`); DATA's segments (.rodata, .data, .tdata, .bss) carry an
    address; input chunks are indented once (`file.o:(chunk)` or `lib.a(member.o):(chunk)` or `<internal>:(chunk)`);
    the symbol lines below each chunk are indented twice and skipped (the chunk carries the size)."""
    rows = []
    section = sub = None
    chunk_indent = None
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = _MAP_LINE.match(line)
            if not m:
                continue
            size = int(m.group(3), 16)
            indent = len(m.group(4))
            text = m.group(5).rstrip()
            if indent == 0:
                if m.group(1) == '-':
                    section, sub = text, None
                else:
                    sub = text
                continue
            if chunk_indent is None:
                chunk_indent = indent
            if indent != chunk_indent:
                continue
            mm = _CHUNK.match(text)
            if mm and section:
                rows.append((section, sub, mm.group(1), mm.group(2), size))
    return rows
