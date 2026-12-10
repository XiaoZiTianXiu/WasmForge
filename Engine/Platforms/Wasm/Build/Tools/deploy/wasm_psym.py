#!/usr/bin/env python3
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Write the Breakpad symbol file (<Game>.wasm.psym) of a Wasm build, for the crash backend (Docs/CrashReporting.md).

    python wasm_psym.py --wasm <Game>.wasm [--debug-wasm <Game>.wasm.debug.wasm] [--symbols <Game>.js.symbols] -o <Game>.wasm.psym
    python wasm_psym.py --lookup <Game>.wasm.psym <hex offset ... | CrashContext.runtime-xml | upload body | folder>
    python wasm_psym.py --module-id <Game>.wasm
    python wasm_psym.py --self-test

Addresses are byte offsets from the start of the SHIPPED .wasm file, the frames of a crash context's <PCallStack> (and the
0x... of a browser's wasm frame). Wasm DWARF counts from the start of the Code section's contents, so every DWARF address
is moved by the shipped .wasm's Code-section contents offset. The records:

    MODULE Wasm <wasm32|wasm64> <id> <Game>.wasm   id: the first 16 bytes of the shipped .wasm's SHA-256 in hex, then age 0
    FILE <n> <path>                                 the DWARF line tables' files (the build maps the engine to /Engine, the
                                                    project to /Project and the emsdk to /emsdk)
    FUNC <addr> <size> 0 <name>                     one per function of the shipped Code section: the body after its size;
                                                    the name the link gave it (the debug .wasm's name section, else
                                                    --symbols), demangled C++ with parameters, as the symbol map has it
    <addr> <size> <line> <file>                     the DWARF line table, under its FUNC; code inlined into a function
                                                    stays in that (outer) FUNC, with the inlined code's own file and line

The DWARF comes from the build's debug .wasm (em++ -gseparate-dwarf, the same link as the shipped .wasm; WasmToolChain.cs).
Its code can differ from the shipped code where Binaryen kept DWARF valid (local declarations in their original order, so
other local indices): each function's instructions are matched one to one (they must agree in everything but local
indices) and line addresses move with them. A debug .wasm from another link stops the tool. Without --debug-wasm (a build
that kept no DWARF: always Shipping and Test, whose optimizing link drops it) the file has no source lines: MODULE, FUNC
records, and under each FUNC one line-0 record over its body in a FILE named after the module (line 0 is Breakpad's "no
line"; the engine's BreakpadSymbolEncoder finds a function only through its line records). Stdlib only.
"""
import argparse
import bisect
from array import array
import hashlib
import html
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

TOMBSTONES = (0xffffffff, 0xfffffffe, 0xffffffffffffffff, 0xfffffffffffffffe)


def leb_u(d, p):
    b = d[p]
    if b < 0x80:
        return b, p + 1
    v, s = b & 0x7f, 7
    while True:
        p += 1
        b = d[p]
        v |= (b & 0x7f) << s
        if b < 0x80:
            return v, p + 1
        s += 7


def leb_s(d, p):
    v = s = 0
    while True:
        b = d[p]
        p += 1
        v |= (b & 0x7f) << s
        s += 7
        if b < 0x80:
            return v - (1 << s) if b & 0x40 else v, p


def skip_leb(d, p):
    while d[p] & 0x80:
        p += 1
    return p + 1


class Module:
    """A wasm file's layout: sections, the defined functions' bodies (file offsets), their link names, the memory's width"""

    def __init__(self, path):
        self.path = path
        self.data = d = open(path, 'rb').read()
        if d[:4] != b'\0asm':
            raise ValueError(f'{path} is not a wasm module')
        self.custom = {}
        self.imported_funcs = 0
        self.memory64 = False
        self.funcs = []           # (entry: the size's offset, body: after the size, end)
        self.code_offset = None   # the Code section's contents (its function count), where DWARF addresses count from
        self.sections = []
        self.type_params = None   # per type index, its parameter count (None: a type section this reader does not know)
        self.func_types = []      # per defined function, its type index
        p = 8
        while p < len(d):
            sid = d[p]
            size, q = leb_u(d, p + 1)
            end = q + size
            self.sections.append((sid, p, q, end))
            if sid == 0:
                n, r = leb_u(d, q)
                self.custom[d[r:r + n].decode('utf-8', 'replace')] = (r + n, end)
            elif sid == 1:
                self._types(q)
            elif sid == 3:
                count, r = leb_u(d, q)
                for _ in range(count):
                    t, r = leb_u(d, r)
                    self.func_types.append(t)
            elif sid == 2:
                self._imports(q)
            elif sid == 5:
                count, r = leb_u(d, q)
                if count and d[r] & 4:
                    self.memory64 = True
            elif sid == 10:
                self.code_offset = q
                count, r = leb_u(d, q)
                for _ in range(count):
                    n, b = leb_u(d, r)
                    self.funcs.append((r, b, b + n))
                    r = b + n
            p = end
        if self.code_offset is None:
            raise ValueError(f'{path} has no Code section')
        self.starts = [f[1] for f in self.funcs]

    def _types(self, p):
        d = self.data
        count, p = leb_u(d, p)
        params = []
        for _ in range(count):
            if d[p] != 0x60:   # a GC type (rec, sub, struct, array): the parameter check is left out
                return
            n, p = leb_u(d, p + 1)
            for _ in range(n):
                p = skip_reftype(d, p)
            params.append(n)
            m, p = leb_u(d, p)
            for _ in range(m):
                p = skip_reftype(d, p)
        self.type_params = params

    def params_of(self, i):
        """The parameter count of defined function i, or None when unknown"""
        if self.type_params is None or i >= len(self.func_types) or self.func_types[i] >= len(self.type_params):
            return None
        return self.type_params[self.func_types[i]]

    def _imports(self, p):
        d = self.data
        count, p = leb_u(d, p)
        for _ in range(count):
            for _ in range(2):
                n, p = leb_u(d, p)
                p += n
            kind, p = d[p], p + 1
            if kind == 0:
                self.imported_funcs += 1
                p = skip_leb(d, p)
            elif kind == 1:   # table: reftype, limits
                p = skip_reftype(d, p)
                flags, p = leb_u(d, p)
                p = skip_leb(d, p)
                if flags & 1:
                    p = skip_leb(d, p)
            elif kind == 2:   # memory: limits
                flags, p = leb_u(d, p)
                self.memory64 |= bool(flags & 4)
                p = skip_leb(d, p)
                if flags & 1:
                    p = skip_leb(d, p)
            elif kind == 3:   # global: valtype, mutability
                p = skip_reftype(d, p) + 1
            elif kind == 4:   # tag: attribute, type
                p = skip_leb(d, p + 1)
            else:
                raise ValueError(f'{self.path}: unknown import kind {kind}')

    def section_bytes(self, name):
        r = self.custom.get(name)
        return self.data[r[0]:r[1]] if r else b''

    def names(self):
        """The name section's function names (wasm-ld writes them demangled), by function index"""
        d, out = self.data, {}
        r = self.custom.get('name')
        if not r:
            return out
        p, end = r
        while p < end:
            sub, p = d[p], p + 1
            size, p = leb_u(d, p)
            if sub == 1:
                count, q = leb_u(d, p)
                for _ in range(count):
                    index, q = leb_u(d, q)
                    n, q = leb_u(d, q)
                    out[index] = d[q:q + n].decode('utf-8', 'replace')
                    q += n
            p += size
        return out

    def func_at(self, offset):
        """The defined function (0-based in the Code section) whose body holds a file offset, or None"""
        i = bisect.bisect_right(self.starts, offset) - 1
        return i if i >= 0 and offset < self.funcs[i][2] else None


def skip_reftype(d, p):
    """A value type: one byte, or (ref null? ht) as 0x63/0x64 and a heap type"""
    b = d[p]
    if b in (0x63, 0x64):
        return skip_leb(d, p + 1)
    return p + 1


def skip_blocktype(d, p):
    b = d[p]
    if b == 0x40 or 0x6a <= b <= 0x7f:
        return p + 1
    if b in (0x63, 0x64):
        return skip_leb(d, p + 1)
    return skip_leb(d, p)   # a type index, s33


def skip_memarg(d, p):
    align, p = leb_u(d, p)
    if align & 0x40:   # multi-memory: a memory index follows
        p = skip_leb(d, p)
    return skip_leb(d, p)


# Immediates per opcode: 0 none, 1 one LEB, 2 two LEBs, 3 memarg, 4 block type, ...
_NONE, _LEB, _LEB2, _MEM, _BLOCK, _BYTES4, _BYTES8, _BRTABLE, _SELECT, _HEAP, _TRYTABLE, _BYTE = range(12)
_OPS = [None] * 256
for _op in (0x00, 0x01, 0x05, 0x0a, 0x0b, 0x0f, 0x19, 0x1a, 0x1b, 0xd1, 0xd3, 0xd4):
    _OPS[_op] = _NONE
for _op in range(0x45, 0xc5):
    _OPS[_op] = _NONE
for _op in (0x02, 0x03, 0x04, 0x06):
    _OPS[_op] = _BLOCK
for _op in (0x07, 0x08, 0x09, 0x0c, 0x0d, 0x10, 0x12, 0x14, 0x15, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26,
            0x3f, 0x40, 0x41, 0x42, 0xd2, 0xd5, 0xd6):
    _OPS[_op] = _LEB   # 0x41/0x42: signed, the same length rule
for _op in (0x11, 0x13):
    _OPS[_op] = _LEB2
for _op in range(0x28, 0x3f):
    _OPS[_op] = _MEM
_OPS[0x43], _OPS[0x44], _OPS[0x0e], _OPS[0x1c], _OPS[0xd0], _OPS[0x1f] = _BYTES4, _BYTES8, _BRTABLE, _SELECT, _HEAP, _TRYTABLE
LOCAL_OPS = (0x20, 0x21, 0x22)
# 0xfc: (sub-opcode: LEBs)
_FC = {8: 2, 9: 1, 10: 2, 11: 1, 12: 2, 13: 1, 14: 2, 15: 1, 16: 1, 17: 1}


def instructions(d, p, end):
    """The offsets of a function body's instructions (after its local declarations), and the end"""
    count, p = leb_u(d, p)
    for _ in range(count):
        p = skip_reftype(d, skip_leb(d, p))
    out = []
    append = out.append
    ops = _OPS
    while p < end:
        append(p)
        op = d[p]
        p += 1
        kind = ops[op]
        if kind == _NONE:
            continue
        if kind == _LEB:
            while d[p] & 0x80:
                p += 1
            p += 1
        elif kind == _MEM:
            p = skip_memarg(d, p)
        elif kind == _BLOCK:
            p = skip_blocktype(d, p)
        elif kind == _LEB2:
            p = skip_leb(d, skip_leb(d, p))
        elif kind == _BYTES4:
            p += 4
        elif kind == _BYTES8:
            p += 8
        elif kind == _BRTABLE:
            n, p = leb_u(d, p)
            for _ in range(n + 1):
                p = skip_leb(d, p)
        elif kind == _SELECT:
            n, p = leb_u(d, p)
            for _ in range(n):
                p = skip_reftype(d, p)
        elif kind == _HEAP:
            p = skip_leb(d, p)
        elif kind == _TRYTABLE:
            p = skip_blocktype(d, p)
            n, p = leb_u(d, p)
            for _ in range(n):
                k, p = d[p], p + 1
                if k in (0, 1):
                    p = skip_leb(d, p)
                p = skip_leb(d, p)
        elif op == 0xfc:
            sub, p = leb_u(d, p)
            for _ in range(_FC.get(sub, 0)):
                p = skip_leb(d, p)
        elif op == 0xfd:
            sub, p = leb_u(d, p)
            if sub <= 11 or sub in (92, 93):
                p = skip_memarg(d, p)
            elif sub in (12, 13):
                p += 16
            elif 21 <= sub <= 34:
                p += 1
            elif 84 <= sub <= 91:
                p = skip_memarg(d, p) + 1
        elif op == 0xfe:
            sub, p = leb_u(d, p)
            if sub == 3:
                p += 1
            else:
                p = skip_memarg(d, p)
        else:
            raise ValueError(f'unknown opcode 0x{op:02x} at 0x{p - 1:x}')
    return out


class CodeMap:
    """Moves an offset in the debug .wasm's code to the shipped .wasm's: per function, a constant shift when the bodies are the
    same bytes, else instruction by instruction (the instructions must agree in everything but local indices)"""

    def __init__(self, debug, shipped):
        if len(debug.funcs) != len(shipped.funcs) or debug.imported_funcs != shipped.imported_funcs:
            raise ValueError(f'{debug.path} is not from the link of {shipped.path}: {len(debug.funcs)} defined and '
                             f'{debug.imported_funcs} imported functions there, {len(shipped.funcs)} and {shipped.imported_funcs} here')
        self.debug, self.shipped = debug, shipped
        self.identical = self.matched = 0
        self.tables = {}
        dd, sd = debug.data, shipped.data
        for i, (w, s) in enumerate(zip(debug.funcs, shipped.funcs)):
            if dd[w[1]:w[2]] == sd[s[1]:s[2]]:
                self.identical += 1
                continue
            a, b = instructions(dd, w[1], w[2]), instructions(sd, s[1], s[2])
            if len(a) != len(b):
                raise ValueError(f'{debug.path} is not from the link of {shipped.path}: function {i + debug.imported_funcs} '
                                 f'has {len(a)} instructions there and {len(b)} here')
            # (the locals may be numbered in another order there, but each local there is one local here, both ways, and a
            # parameter keeps its index: Binaryen reorders only the declared locals)
            there_to_here, here_to_there = {}, {}
            params = shipped.params_of(i)
            if params is not None and debug.params_of(i) != params:
                raise ValueError(f'{debug.path} is not from the link of {shipped.path}: function {i + debug.imported_funcs} '
                                 f'has {debug.params_of(i)} parameters there and {params} here')
            for k, (x, y) in enumerate(zip(a, b)):
                xe = a[k + 1] if k + 1 < len(a) else w[2]
                ye = b[k + 1] if k + 1 < len(b) else s[2]
                same = dd[x] == sd[y] and (dd[x] in LOCAL_OPS or dd[x:xe] == sd[y:ye])
                if same and dd[x] in LOCAL_OPS:
                    li, lj = leb_u(dd, x + 1)[0], leb_u(sd, y + 1)[0]
                    same = (there_to_here.setdefault(li, lj) == lj and here_to_there.setdefault(lj, li) == li
                            and (params is None or (li < params) == (lj < params)) and (params is None or li >= params or li == lj))
                if not same:
                    raise ValueError(f'{debug.path} is not from the link of {shipped.path}: function '
                                     f'{i + debug.imported_funcs} differs at its instruction {k} (0x{x:x} there, 0x{y:x} here)')
            self.tables[i] = (array('Q', a), array('Q', b))   # (compact: one entry per instruction, many functions)
            self.matched += 1

    def to_shipped(self, offset):
        """A debug-.wasm file offset as a shipped-.wasm file offset (None outside a function body)"""
        i = self.debug.func_at(offset)
        if i is None:
            return None
        w, s = self.debug.funcs[i], self.shipped.funcs[i]
        t = self.tables.get(i)
        if t is None:
            return offset - w[1] + s[1]
        a, b = t
        k = bisect.bisect_right(a, offset) - 1
        if k < 0:
            return s[1]   # the local declarations: the body's start
        # inside an instruction: as far into the shipped one (whose immediate may be shorter)
        size = (b[k + 1] if k + 1 < len(b) else s[2]) - b[k]
        return b[k] + min(offset - a[k], size - 1)

    def end_to_shipped(self, offset, func):
        """The end of a range in the debug .wasm's function func (exclusive) in the shipped .wasm"""
        w, s = self.debug.funcs[func], self.shipped.funcs[func]
        if offset >= w[2]:
            return s[2]
        t = self.tables.get(func)
        if t is None:
            return offset - w[1] + s[1]
        a, b = t
        k = bisect.bisect_left(a, offset)
        return b[k] if k < len(b) and a[k] == offset else self.to_shipped(offset)


# DWARF (versions 2 to 5; Binaryen keeps DWARF 4 valid, which WasmToolChain.cs asks for)
DW_FORM_SIZES = {0x0b: 1, 0x05: 2, 0x06: 4, 0x07: 8, 0x11: 1, 0x12: 2, 0x13: 4, 0x14: 8, 0x0c: 1, 0x19: 0, 0x1e: 16,
                 0x20: 8, 0x25: 1, 0x26: 2, 0x27: 3, 0x28: 4, 0x29: 1, 0x2a: 2, 0x2b: 3, 0x2c: 4, 0x1c: 4}


class Dwarf:
    def __init__(self, module):
        m = module
        self.info = m.section_bytes('.debug_info')
        self.abbrev = m.section_bytes('.debug_abbrev')
        self.str = m.section_bytes('.debug_str')
        self.line_str = m.section_bytes('.debug_line_str')
        self.line = m.section_bytes('.debug_line')
        self.str_offsets = m.section_bytes('.debug_str_offsets')
        self._abbrevs = {}
        self.skipped_units = 0
        self.resynced_units = 0

    def abbrevs(self, offset):
        table = self._abbrevs.get(offset)
        if table is not None:
            return table
        d, p, table = self.abbrev, offset, {}
        while True:
            code, p = leb_u(d, p)
            if code == 0:
                break
            tag, p = leb_u(d, p)
            children, p = d[p], p + 1
            attrs = []
            while True:
                name, p = leb_u(d, p)
                form, p = leb_u(d, p)
                implicit = None
                if form == 0x21:
                    implicit, p = leb_s(d, p)
                if name == 0 and form == 0:
                    break
                attrs.append((name, form, implicit))
            table[code] = (tag, children, attrs)
        self._abbrevs[offset] = table
        return table

    def _cstr(self, buf, p):
        e = buf.index(b'\0', p)
        return buf[p:e].decode('utf-8', 'replace')

    def form(self, d, p, form, addr_size, offset_size, version, implicit, str_base):
        """(value, next offset) of one attribute; strings are decoded, other values are numbers or None"""
        size = DW_FORM_SIZES.get(form)
        if form == 0x08:  # string
            e = d.index(b'\0', p)
            return d[p:e].decode('utf-8', 'replace'), e + 1
        if form == 0x0e:  # strp
            v = int.from_bytes(d[p:p + offset_size], 'little')
            return self._cstr(self.str, v), p + offset_size
        if form == 0x1f:  # line_strp
            v = int.from_bytes(d[p:p + offset_size], 'little')
            return self._cstr(self.line_str, v), p + offset_size
        if form in (0x1a, 0x25, 0x26, 0x27, 0x28):  # strx
            if form == 0x1a:
                index, p = leb_u(d, p)
            else:
                index, p = int.from_bytes(d[p:p + size], 'little'), p + size
            at = str_base + index * offset_size
            return self._cstr(self.str, int.from_bytes(self.str_offsets[at:at + offset_size], 'little')), p
        if size is not None:
            return int.from_bytes(d[p:p + size], 'little'), p + size
        if form == 0x01:  # addr
            return int.from_bytes(d[p:p + addr_size], 'little'), p + addr_size
        if form in (0x0f, 0x15, 0x1b, 0x22, 0x23):  # udata, ref_udata, addrx, loclistx, rnglistx
            return leb_u(d, p)
        if form == 0x0d:  # sdata
            return leb_s(d, p)
        if form in (0x10, 0x17, 0x1d):  # ref_addr (offset size from v3), sec_offset, strp_sup
            n = offset_size if (form != 0x10 or version >= 3) else addr_size
            return int.from_bytes(d[p:p + n], 'little'), p + n
        if form in (0x09, 0x18):  # block, exprloc (ULEB length)
            n, p = leb_u(d, p)
            return None, p + n
        if form == 0x04:  # block4
            return None, p + 4 + int.from_bytes(d[p:p + 4], 'little')
        if form == 0x03:  # block2
            return None, p + 2 + int.from_bytes(d[p:p + 2], 'little')
        if form == 0x0a:  # block1
            return None, p + 1 + d[p]
        if form == 0x21:  # implicit_const
            return implicit, p
        if form == 0x16:  # indirect
            real, p = leb_u(d, p)
            return self.form(d, p, real, addr_size, offset_size, version, implicit, str_base)
        raise ValueError(f'unsupported DWARF form 0x{form:x}')

    def _header(self, p):
        """A unit header at p: (version, address size, offset size, abbrev offset, first DIE, declared end), or None"""
        d = self.info
        if p + 11 > len(d):
            return None
        length = int.from_bytes(d[p:p + 4], 'little')
        offset_size, hdr = 4, p + 4
        if length == 0xffffffff:
            length = int.from_bytes(d[p + 4:p + 12], 'little')
            offset_size, hdr = 8, p + 12
        end = hdr + length
        version = int.from_bytes(d[hdr:hdr + 2], 'little')
        if not 2 <= version <= 5 or length < 7:
            return None
        end = min(end, len(d))   # a stale length (Binaryen) can run past the section: its DIE tree ends it
        q = hdr + 2
        if version >= 5:
            unit_type, addr_size = d[q], d[q + 1]
            abbrev_off = int.from_bytes(d[q + 2:q + 2 + offset_size], 'little')
            q += 2 + offset_size
            if unit_type in (2, 6):    # type units: signature, type offset
                q += 8 + offset_size
            elif unit_type in (4, 5):  # skeleton, split: dwo id
                q += 8
        else:
            abbrev_off = int.from_bytes(d[q:q + offset_size], 'little')
            addr_size = d[q + offset_size]
            q += offset_size + 1
        if abbrev_off >= len(self.abbrev) or addr_size not in (4, 8):
            return None
        return version, addr_size, offset_size, abbrev_off, q, end

    def _resync(self, p):
        """The next compile unit header at or after p whose first DIE is a compile unit, or None"""
        d = self.info
        # (searched in place, from p: no copy of the rest of the section per resynchronization)
        for m in re.compile(rb'(?s)(?=.{4}[\x02-\x05]\x00.{4}[\x04\x08])').finditer(d, p):
            q = m.start()
            h = self._header(q)
            if h is None or h[0] >= 5:
                continue
            try:
                code, _ = leb_u(d, h[4])
                if self.abbrevs(h[3]).get(code, (0,))[0] == 0x11:
                    return q
            except (ValueError, IndexError, KeyError):
                continue
        return None

    def units(self):
        """Per compile unit: its version, address size, stmt_list, comp_dir, name, and its subprograms with code
        (low_pc, high_pc or None, name). Binaryen's DWARF update can leave a unit's length stale (its DIEs end earlier) or a
        unit unreadable: the DIE tree's own end is used when the declared end holds no unit header, else the next compile
        unit header is searched for"""
        p, out = 0, []
        while p < len(self.info):
            h = self._header(p)
            if h is None:
                q = self._resync(p + 1)
                self.skipped_units += 1
                if q is None:
                    break
                self.resynced_units += 1
                p = q
                continue
            version, addr_size, offset_size, abbrev_off, q, end = h
            real_end = None
            try:
                unit, real_end = self._unit(self.info, q, end, version, addr_size, offset_size, abbrev_off)
                out.append(unit)
            except (ValueError, IndexError, KeyError):
                self.skipped_units += 1
                out.append({'version': version, 'addr_size': addr_size, 'stmt_list': None, 'comp_dir': '', 'name': '',
                            'subprograms': [], 'unreadable': True})
            # (the header clamps a length past the section to its end, so a unit can also end early there)
            if real_end is not None and real_end < end and self._header(real_end) and (end >= len(self.info) or self._header(end) is None):
                end = real_end
                self.resynced_units += 1
            elif end < len(self.info) and self._header(end) is None:
                end = self._resync(p + 1) or len(self.info)
                self.resynced_units += 1
            p = end
        return out

    def _unit(self, d, p, end, version, addr_size, offset_size, abbrev_off):
        table = self.abbrevs(abbrev_off)
        unit = {'version': version, 'addr_size': addr_size, 'stmt_list': None, 'comp_dir': '', 'name': '', 'subprograms': []}
        str_base = 8 if version >= 5 else 0
        first = True
        depth = 0
        form = self.form
        while p < end:
            code, p = leb_u(d, p)
            if code == 0:
                depth -= 1
                if depth <= 0:
                    break
                continue
            tag, children, attrs = table[code]
            low = high = name = None
            high_is_size = False
            for at, fm, implicit in attrs:
                v, p = form(d, p, fm, addr_size, offset_size, version, implicit, str_base)
                if first:
                    if at == 0x10:
                        unit['stmt_list'] = v
                    elif at == 0x1b:
                        unit['comp_dir'] = v or ''
                    elif at == 0x03:
                        unit['name'] = v or ''
                    elif at == 0x72:   # str_offsets_base
                        str_base = v
                if at == 0x11:
                    low = v
                elif at == 0x12:
                    high, high_is_size = v, fm != 0x01
                elif at in (0x03, 0x6e, 0x2007):
                    if isinstance(v, str) and (name is None or at != 0x03):
                        name = v
            if children:
                depth += 1
            elif first:
                break
            first = False
            if tag == 0x2e and low is not None and low not in TOMBSTONES and low != 0:
                unit['subprograms'].append((low, (low + high) if high_is_size and high is not None else high, name))
        return unit, p

    def programs(self):
        """The offsets of the line programs in .debug_line, by their own lengths"""
        d, p, out = self.line, 0, []
        while p + 4 <= len(d):
            length = int.from_bytes(d[p:p + 4], 'little')
            size = 4
            if length == 0xffffffff:
                length, size = int.from_bytes(d[p + 4:p + 12], 'little'), 12
            if length == 0 or p + size + length > len(d):
                break
            out.append(p)
            p += size + length
        return out

    def lines(self, offset, comp_dir, addr_size):
        """One line program: (file table [path], sequences [[(address, file, line)...], end address])"""
        d = self.line
        p = offset
        length = int.from_bytes(d[p:p + 4], 'little')
        offset_size = 4
        p += 4
        if length == 0xffffffff:
            length = int.from_bytes(d[p:p + 8], 'little')
            offset_size = 8
            p += 8
        end = p + length
        version = int.from_bytes(d[p:p + 2], 'little')
        p += 2
        if version >= 5:
            p += 2   # address size, segment selector size
        header_length = int.from_bytes(d[p:p + offset_size], 'little')
        p += offset_size
        program = p + header_length
        min_inst = d[p]
        p += 1
        if version >= 4:
            p += 1   # maximum operations per instruction
        p += 1      # default_is_stmt
        line_base = d[p] - 256 if d[p] > 127 else d[p]
        line_range, opcode_base = d[p + 1], d[p + 2]
        lengths = d[p + 3:p + 2 + opcode_base]
        p += 2 + opcode_base
        dirs, files = [], []
        if version >= 5:
            def entries(p):
                fmt_count, p = d[p], p + 1
                fmts = []
                for _ in range(fmt_count):
                    ct, p = leb_u(d, p)
                    fm, p = leb_u(d, p)
                    fmts.append((ct, fm))
                count, p = leb_u(d, p)
                items = []
                for _ in range(count):
                    item = {}
                    for ct, fm in fmts:
                        v, p = self.form(d, p, fm, addr_size, offset_size, version, None, 0)
                        item[ct] = v
                    items.append(item)
                return items, p
            ditems, p = entries(p)
            dirs = [i.get(1) or '' for i in ditems]
            fitems, p = entries(p)
            files = [(i.get(1) or '', i.get(2) or 0) for i in fitems]
        else:
            dirs = [comp_dir]
            while d[p]:
                e = d.index(b'\0', p)
                dirs.append(d[p:e].decode('utf-8', 'replace'))
                p = e + 1
            p += 1
            files = [('', 0)]
            while d[p]:
                e = d.index(b'\0', p)
                name = d[p:e].decode('utf-8', 'replace')
                p = e + 1
                di, p = leb_u(d, p)
                p = skip_leb(d, skip_leb(d, p))
                files.append((name, di))
        paths = []
        for name, di in files:
            if not name:   # DWARF 4's file 0: none
                paths.append('')
                continue
            folder = dirs[di] if di < len(dirs) else ''
            if folder and not _is_abs(folder) and comp_dir and folder is not comp_dir:
                folder = comp_dir.rstrip('/\\') + '/' + folder
            path = name if _is_abs(name) else ((folder.rstrip('/\\') + '/' + name) if folder else name)
            paths.append(_clean(path))
        # the state machine; rows are (address, file, line)
        sequences = []
        rows = []
        address = 0
        file = 1
        line = 1
        p = program
        adjusted_range = line_range
        while p < end:
            op = d[p]
            p += 1
            if op >= opcode_base:
                adj = op - opcode_base
                address += (adj // adjusted_range) * min_inst
                line += line_base + adj % adjusted_range
                rows.append((address, file, line))
            elif op == 0:
                n, p = leb_u(d, p)
                sub = d[p]
                if sub == 1:   # end_sequence
                    sequences.append((rows, address))
                    rows = []
                    address, file, line = 0, 1, 1
                elif sub == 2:  # set_address
                    address = int.from_bytes(d[p + 1:p + n], 'little')
                elif sub == 3:  # define_file: name, directory index, time, length
                    e = d.index(b'\0', p + 1)
                    name = d[p + 1:e].decode('utf-8', 'replace')
                    di, _ = leb_u(d, e + 1)
                    folder = dirs[di] if di < len(dirs) else ''
                    if folder and not _is_abs(folder) and comp_dir and folder is not comp_dir:
                        folder = comp_dir.rstrip('/\\') + '/' + folder
                    paths.append(_clean(name if _is_abs(name) else ((folder.rstrip('/\\') + '/' + name) if folder else name)))
                p += n
            elif op == 1:     # copy
                rows.append((address, file, line))
            elif op == 2:     # advance_pc
                v, p = leb_u(d, p)
                address += v * min_inst
            elif op == 3:     # advance_line
                v, p = leb_s(d, p)
                line += v
            elif op == 4:     # set_file
                file, p = leb_u(d, p)
            elif op == 8:     # const_add_pc
                address += ((255 - opcode_base) // adjusted_range) * min_inst
            elif op == 9:     # fixed_advance_pc
                address += int.from_bytes(d[p:p + 2], 'little')
                p += 2
            elif op in (5, 7, 6, 10, 11):  # column (LEB) / basic_block, negate_stmt, prologue_end, epilogue_begin (none)
                if op == 5:
                    p = skip_leb(d, p)
            else:
                for _ in range(lengths[op - 1]):
                    p = skip_leb(d, p)
        return paths, sequences


def _is_abs(path):
    return path.startswith('/') or path.startswith('\\') or (len(path) > 2 and path[1] == ':')


def _clean(path):
    path = path.replace('\\', '/')
    parts = []
    for part in path.split('/'):
        if part == '..' and parts and parts[-1] not in ('', '..'):
            parts.pop()
        elif part != '.' and (part or not parts):
            parts.append(part)
    return '/'.join(parts)


def module_id(data):
    return hashlib.sha256(data).hexdigest()[:32].upper() + '0'


def demangle(names, cxxfilt):
    """Names that are still mangled (_Z...) through llvm-cxxfilt, when there is one"""
    mangled = sorted({n for n in names.values() if n.startswith('_Z')})
    if not mangled or not cxxfilt:
        return names
    out = subprocess.run([cxxfilt], input='\n'.join(mangled) + '\n', capture_output=True, text=True, encoding='utf-8',
                         errors='replace').stdout.split('\n')
    table = dict(zip(mangled, out))
    return {k: table.get(v) or v for k, v in names.items()}


def find_cxxfilt():
    for root in (os.environ.get('WASM_EMSDK_ROOT'), os.environ.get('EMSDK')):
        if root:
            for exe in ('llvm-cxxfilt', 'llvm-cxxfilt.exe'):
                path = os.path.join(root, 'upstream', 'bin', exe)
                if os.path.isfile(path):
                    return path
    return shutil.which('llvm-cxxfilt')


def load_symbol_map(path):
    table = {}
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            index, sep, name = line.rstrip('\n').partition(':')
            if sep and index.isdigit():
                table[int(index)] = name
    return table


def write_psym(wasm, out, debug_wasm=None, symbols=None, module_name=None, log=print):
    """Writes the .psym; returns its statistics"""
    t0 = time.time()
    shipped = Module(wasm)
    stats = {'module': module_name or os.path.basename(wasm), 'code_offset': shipped.code_offset, 'functions': len(shipped.funcs)}
    debug = Module(debug_wasm) if debug_wasm else None
    names = {}
    if debug:
        names = debug.names()
        stats['names_from'] = 'debug .wasm name section'
    if not names and shipped.custom.get('name'):
        names = shipped.names()
        stats['names_from'] = 'shipped .wasm name section'
    # (a link whose extra arguments kept em++ from writing the map: the names come from a name section, else wasm-function[N])
    if symbols and not os.path.isfile(symbols):
        log(f'wasm_psym: warning: no symbol map {symbols}: functions are named from a name section, else by index')
        stats['symbol_map_missing'] = os.path.basename(symbols)
        symbols = None
    sym = load_symbol_map(symbols) if symbols else {}
    if sym:
        # the map lists every function, imported ones first: one with another count is another link's (a stale file)
        total = shipped.imported_funcs + len(shipped.funcs)
        if max(sym) != total - 1:
            raise ValueError(f'{symbols} is not the symbol map of {wasm}: it names functions up to {max(sym)}, the module has {total}')
    if not names and sym:
        names = dict(sym)
        stats['names_from'] = os.path.basename(symbols)
    elif sym:
        stats['names_differing_from_symbol_map'] = sum(1 for k, v in sym.items() if names.get(k, v) != v)
        # a name section that leaves functions out: the map names them
        filled = 0
        for k, v in sym.items():
            if k not in names:
                names[k] = v
                filled += 1
        if filled:
            stats['names_filled_from_symbol_map'] = filled
    names = demangle(names, find_cxxfilt())
    func_lines = {}
    files = {}
    if debug:
        if debug.code_offset is None or not debug.custom.get('.debug_line'):
            raise ValueError(f'{debug_wasm} has no DWARF line table (.debug_line)')
        cmap = CodeMap(debug, shipped)
        stats.update(debug_code_offset=debug.code_offset, functions_identical=cmap.identical, functions_matched=cmap.matched)
        dwarf = Dwarf(debug)
        units = dwarf.units()
        stats['units'] = len(units)
        rows_kept = rows_dropped = sequences_replaced = 0
        subprograms = subprograms_at_start = 0
        dbase = debug.code_offset
        by_stmt = {}
        for unit in units:
            for low, high, name in unit['subprograms']:
                f = debug.func_at(low + dbase)
                subprograms += 1
                if f is not None and low + dbase == debug.funcs[f][1]:
                    subprograms_at_start += 1
            if unit['stmt_list'] is not None:
                by_stmt[unit['stmt_list']] = unit
        programs = dwarf.programs()
        # Binaryen rewrites .debug_line and can leave DW_AT_stmt_list at the old offsets: the units and their line programs
        # are then paired in order (both are in link order), when they are as many and the old offsets increase
        stmts = [u['stmt_list'] for u in units if u['stmt_list'] is not None]
        program_offsets = set(programs)
        if any(x not in program_offsets for x in stmts) and len(units) == len(programs) and stmts == sorted(set(stmts)):
            by_stmt = dict(zip(programs, units))
            stats['line_programs_paired_by_order'] = len(programs)
        # A program paired with no unit: the folder every readable unit has, when they all have the same one (a UBT build's
        # compiles all run in Engine/Source, mapped to /Engine/Source)
        folders = {u['comp_dir'] for u in units if not u.get('unreadable')}
        common = folders.pop() if len(folders) == 1 else ''
        programs_without_unit = 0
        for offset in programs:
            unit = by_stmt.get(offset)
            if unit is None:
                programs_without_unit += 1
            try:
                paths, sequences = dwarf.lines(offset, unit['comp_dir'] if unit else common, unit['addr_size'] if unit else 4)
            except (ValueError, IndexError):
                stats['line_programs_unreadable'] = stats.get('line_programs_unreadable', 0) + 1
                continue
            numbers = [files.setdefault(path, len(files)) if path else None for path in paths]
            for rows, end_address in sequences:
                if not rows or rows[0][0] in TOMBSTONES:
                    continue
                # the sequence's rows, per function (one function in practice: LLVM gives each function its own sequence)
                per = {}
                for k, (address, file, line) in enumerate(rows):
                    start = address + dbase
                    stop = (rows[k + 1][0] if k + 1 < len(rows) else end_address) + dbase
                    f = debug.func_at(start)
                    # (a row of line 0 stays: Breakpad's "no line" for its range, not the line before it)
                    if f is None or stop <= start or file >= len(numbers) or numbers[file] is None:
                        rows_dropped += 1
                        continue
                    per.setdefault(f, []).append((start, min(stop, debug.funcs[f][2]), line, numbers[file]))
                for f, kept in per.items():
                    body, end = debug.funcs[f][1], debug.funcs[f][2]
                    score = (kept[0][0] == body, kept[-1][1] == end or end_address + dbase == end, sum(b - a for a, b, _, _ in kept))
                    best = func_lines.get(f)
                    if best is None or score > best[0]:
                        if best is not None:
                            sequences_replaced += 1
                        func_lines[f] = (score, kept)
                    else:
                        sequences_replaced += 1
        # Several sequences for one function: the copies of an inline or template function from other compile units, which
        # the link dropped but whose line rows Binaryen moved onto the copy it kept. The function's own sequence spans its
        # body from start to end; only that one (else the one covering most) is kept
        for f, (score, kept) in list(func_lines.items()):
            moved = []
            for start, stop, line, number in kept:
                s0 = cmap.to_shipped(start)
                s1 = min(cmap.end_to_shipped(stop, f), shipped.funcs[f][2])
                if s1 > s0:
                    moved.append((s0, s1 - s0, line, number))
                    rows_kept += 1
                else:
                    rows_dropped += 1
            func_lines[f] = moved
        stats['line_sequences_not_kept'] = sequences_replaced
        stats.update(line_programs=len(programs), line_programs_without_unit=programs_without_unit, line_programs_folder=common)
        stats.update(dwarf_subprograms=subprograms, dwarf_subprograms_at_a_body_start=subprograms_at_start,
                     line_records=rows_kept, line_rows_dropped=rows_dropped, files=len(files),
                     dwarf_units_skipped=dwarf.skipped_units, dwarf_units_resynced=dwarf.resynced_units)
    module = module_id(shipped.data)
    stats['module_id'] = module
    arch = 'wasm64' if shipped.memory64 else 'wasm32'
    tmp = out + '.tmp'
    with open(tmp, 'w', encoding='utf-8', newline='\n') as f:
        w = f.write
        w(f'MODULE Wasm {arch} {module} {stats["module"]}\n')
        for path, number in sorted(files.items(), key=lambda x: x[1]):
            w(f'FILE {number} {path}\n')
        # A function without line records gets one record of line 0 over its body, in a FILE named after the module: tools that
        # build their lookup from line records (the engine's BreakpadSymbolEncoder) then find the function, and Breakpad reads
        # line 0 as no line
        no_line_file = len(files)
        any_no_line = any(not func_lines.get(i) or min(r[0] for r in func_lines[i]) > shipped.funcs[i][1] for i in range(len(shipped.funcs)))
        if any_no_line:
            w(f'FILE {no_line_file} {stats["module"]}\n')
        # (the engine's BreakpadSymbolEncoder ends its last record 4 bytes after it starts, and skips a record of the same line
        # and file as the one before: the last function's closing record names another FILE entry for the module)
        last_file = no_line_file + (1 if any_no_line else 0)   # (FILE numbers stay consecutive)
        w(f'FILE {last_file} {stats["module"]}\n')
        unnamed = 0
        for i, (entry, body, end) in enumerate(shipped.funcs):
            index = i + shipped.imported_funcs
            name = names.get(index)
            if not name:
                unnamed += 1
                name = f'wasm-function[{index}]'
            # A FUNC reaches the next function's body: the next entry's size LEB between them holds no code, and the engine's
            # BreakpadSymbolEncoder would fill that gap with a dummy record and place its own last record after the last gap,
            # inside the last function
            reach = shipped.funcs[i + 1][1] if i + 1 < len(shipped.funcs) else end
            w(f'FUNC {body:x} {reach - body:x} 0 {name}\n')
            # the last function's closing record takes its last 4 bytes, so its other line records end before them (a
            # function's line records never overlap in the Breakpad format)
            closing = i == len(shipped.funcs) - 1 and end - body > 4
            limit = end - 4 if closing else end
            lines = func_lines.get(i)
            if lines:
                lines.sort()
                last = body
                # (the body's start before its first line row: a line-0 record, so the function's start is looked up too)
                if lines[0][0] > body:
                    last = min(lines[0][0], limit)
                    w(f'{body:x} {last - body:x} 0 {no_line_file}\n')
                for a, size, line, file in lines:
                    if a < last:   # overlapping rows (a duplicate sequence): keep the first
                        if a + size <= last:
                            continue
                        size -= last - a
                        a = last
                    size = min(a + size, limit) - a
                    if size <= 0:
                        continue
                    w(f'{a:x} {size:x} {line} {file}\n')
                    last = a + size
            elif limit > body:
                w(f'{body:x} {limit - body:x} 0 {no_line_file}\n')
            if closing:
                w(f'{end - 4:x} 4 0 {last_file}\n')
        stats['unnamed_functions'] = unnamed
    os.replace(tmp, out)
    stats['seconds'] = round(time.time() - t0, 1)
    stats['bytes'] = os.path.getsize(out)
    return stats


class Psym:
    """A .psym for lookups: address -> (FUNC name, file, line), as a Breakpad symbolizer reads it"""

    def __init__(self, path):
        self.files = {}
        self.funcs = []   # (address, size, name, [(address, size, line, file)])
        self.module = None
        with open(path, encoding='utf-8') as f:
            for line in f:
                if line.startswith('FUNC '):
                    _, a, s, _, name = line.rstrip('\n').split(' ', 4)
                    self.funcs.append((int(a, 16), int(s, 16), name, []))
                elif line.startswith('FILE '):
                    _, n, path_ = line.rstrip('\n').split(' ', 2)
                    self.files[int(n)] = path_
                elif line.startswith('MODULE '):
                    self.module = line.split()
                elif line[:1] in '0123456789abcdef' and self.funcs:
                    a, s, ln, fn = line.split()
                    self.funcs[-1][3].append((int(a, 16), int(s, 16), int(ln), int(fn)))
        self.funcs.sort()
        self.starts = [f[0] for f in self.funcs]

    def lookup(self, address):
        i = bisect.bisect_right(self.starts, address) - 1
        if i < 0 or address >= self.funcs[i][0] + self.funcs[i][1]:
            return None
        a, s, name, lines = self.funcs[i]
        k = bisect.bisect_right(lines, (address, float('inf'))) - 1
        if k >= 0 and address < lines[k][0] + lines[k][1]:
            return name, a, self.files.get(lines[k][3], '?'), lines[k][2]
        return name, a, None, None


def report_offsets(arg):
    """The frames (module, offset) of a crash report (the <PCallStack> of CrashContext.runtime-xml, an upload body or a
    folder), or hex numbers (module None)"""
    if os.path.exists(arg):
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import symbolize
        data = symbolize.read_input(arg)
        if data[:3] == b'CR1' or symbolize._is_zlib(data):
            _, contents = symbolize.read_container(data)
            data = contents.get(symbolize.CONTEXT_FILE, b'')
        text = data.decode('utf-8', 'replace')
        if text.lstrip().startswith('{'):   # the JSON format: its context holds the frames
            try:
                report = json.loads(text)
                text = report.get('context') or text if isinstance(report, dict) else text
            except ValueError:
                pass
        # a crash context: its <PCallStack> only, with the XML's character references read
        portable = re.search(r'<PCallStack>(.*?)</PCallStack>', text, re.S)
        if portable:
            text = html.unescape(portable.group(1))
        return [(m.group(1).split()[0], int(m.group(2), 16) + int(m.group(3), 16)) for m in symbolize.PORTABLE.finditer(text)]
    return [(None, int(arg, 16))]


def _tiny_wasm(locals_order):
    """A module with one import and two defined functions; locals_order picks how the second declares its locals (the
    debug .wasm's order or the shipped one's): (i64, i32, i64) or (i32, i64 x2), with local.get immediates to match"""
    def vec(items):
        return bytes([len(items)]) + b''.join(items)

    def section(sid, payload):
        return bytes([sid]) + _uleb(len(payload)) + payload
    types = section(1, vec([b'\x60\x00\x00']))
    imports = section(2, vec([b'\x01m\x01f\x00\x00']))
    funcs = section(3, vec([b'\x00', b'\x00']))
    body1 = b'\x00\x01\x10\x00\x0b'                 # no locals; nop; call 0; end
    if locals_order == 'debug':
        decl, gets = b'\x03\x01\x7e\x01\x7f\x01\x7e', b'\x20\x00\x1a\x20\x02\x1a'
    else:
        decl, gets = b'\x02\x01\x7f\x02\x7e', b'\x20\x01\x1a\x20\x02\x1a'
    body2 = decl + b'\x01' + gets + b'\x41\x80\x01\x1a\x0b'   # nop; local.get a; drop; local.get b; drop; i32.const 128; drop
    code = section(10, vec([_uleb(len(body1)) + body1, _uleb(len(body2)) + body2]))
    names = b'\x04name' + b'\x01' + _uleb(len(vec([b'\x01\x05Outer', b'\x02\x0aInner(int)']))) + vec([b'\x01\x05Outer', b'\x02\x0aInner(int)'])
    return b'\0asm\x01\0\0\0' + types + imports + funcs + code + bytes([0]) + _uleb(len(names)) + names


def _uleb(v):
    out = bytearray()
    while True:
        b = v & 0x7f
        v >>= 7
        out.append(b | (0x80 if v else 0))
        if not v:
            return bytes(out)


def _custom(name, payload):
    n = name.encode()
    body = _uleb(len(n)) + n + payload
    return bytes([0]) + _uleb(len(body)) + body


def _dwarf_for(module_bytes):
    """A DWARF 4 compile unit and a line program for _tiny_wasm('debug'): the second function's instructions are on lines
    10, 11 and 12 of /Engine/Source/T.cpp"""
    tmp = tempfile.NamedTemporaryFile(delete=False, suffix='.wasm')
    tmp.write(module_bytes)
    tmp.close()
    m = Module(tmp.name)
    os.unlink(tmp.name)
    base = m.code_offset
    body, end = m.funcs[1][1], m.funcs[1][2]
    first = instructions(m.data, body, end)
    a0, a1, a2 = first[0] - base, first[1] - base, first[3] - base
    end_a = end - base
    abbrev = bytes([1, 0x11, 1, 0x10, 0x17, 0x1b, 0x08, 0, 0, 2, 0x2e, 0, 0x11, 0x01, 0x12, 0x06, 0x03, 0x08, 0, 0, 0])
    die = bytes([1]) + (0).to_bytes(4, 'little') + b'/Engine/Source\0'
    die += bytes([2]) + (body - base).to_bytes(4, 'little') + (end - body).to_bytes(4, 'little') + b'Inner\0' + b'\0'
    info = (4).to_bytes(2, 'little') + (0).to_bytes(4, 'little') + bytes([4]) + die
    info = len(info).to_bytes(4, 'little') + info
    hdr = bytes([1, 1, 1, 0xfb, 14, 13]) + bytes([0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 1]) + b'\0' + b'T.cpp\0\0\0\0' + b'\0'
    prog = bytes([0, 5, 2]) + a0.to_bytes(4, 'little') + bytes([3]) + _sleb(9) + bytes([1])
    prog += bytes([2]) + _uleb(a1 - a0) + bytes([3, 1, 1]) + bytes([2]) + _uleb(a2 - a1) + bytes([3, 1, 1])
    prog += bytes([2]) + _uleb(end_a - a2) + bytes([0, 1, 1])
    body_ = (4).to_bytes(2, 'little') + len(hdr).to_bytes(4, 'little') + hdr + prog
    line = len(body_).to_bytes(4, 'little') + body_
    return _custom('.debug_abbrev', abbrev) + _custom('.debug_info', info) + _custom('.debug_line', line)


def _sleb(v):
    out = bytearray()
    while True:
        b = v & 0x7f
        v >>= 7
        done = (v == 0 and not b & 0x40) or (v == -1 and b & 0x40)
        out.append(b | (0 if done else 0x80))
        if done:
            return bytes(out)


def _breakpad_problems(text):
    """What in a .psym breaks the Breakpad symbol format: MODULE first, then FILE <n> <path> records, then FUNC <addr> <size>
    <param_size> <name> records, each followed by its line records <addr> <size> <line> <filenum>, in hex but the line and the
    file number, inside the FUNC, not overlapping, naming a FILE"""
    problems = []
    lines = text.split('\n')
    if not lines[0].startswith('MODULE '):
        problems.append('the first line is not MODULE')
    files, func, last, seen_func = set(), None, None, False
    for n, line in enumerate(lines[1:], 2):
        if not line:
            continue
        parts = line.split(' ')
        if parts[0] == 'FILE':
            if seen_func or len(parts) < 3 or not parts[1].isdigit():
                problems.append(f'line {n}: FILE after a FUNC or malformed')
            else:
                files.add(int(parts[1]))
        elif parts[0] == 'FUNC':
            seen_func = True
            try:
                func = (int(parts[1], 16), int(parts[2], 16))
                int(parts[3], 16)
                last = func[0]
            except (IndexError, ValueError):
                problems.append(f'line {n}: malformed FUNC')
            if len(parts) < 5:
                problems.append(f'line {n}: FUNC without a name')
        else:
            try:
                a, s, ln, fn = int(parts[0], 16), int(parts[1], 16), int(parts[2]), int(parts[3])
            except (IndexError, ValueError):
                problems.append(f'line {n}: malformed line record')
                continue
            if len(parts) != 4 or func is None:
                problems.append(f'line {n}: a line record outside a FUNC, or with more fields')
            elif fn not in files:
                problems.append(f'line {n}: file {fn} has no FILE record')
            elif s <= 0 or a < last or a + s > func[0] + func[1]:
                problems.append(f'line {n}: outside its FUNC or overlapping the record before')
            else:
                last = a + s
    return problems


def self_test():
    ok = True

    def expect(hit, what):
        nonlocal ok
        ok &= bool(hit)
        print(('pass' if hit else 'FAIL') + ' ' + what)
    with tempfile.TemporaryDirectory() as d:
        debug_bytes = _tiny_wasm('debug')
        debug_path, shipped_path = os.path.join(d, 'Game.wasm.debug.wasm'), os.path.join(d, 'Game.wasm')
        open(debug_path, 'wb').write(debug_bytes + _dwarf_for(debug_bytes))
        shipped_bytes = _tiny_wasm('shipped')
        open(shipped_path, 'wb').write(shipped_bytes)
        out = os.path.join(d, 'Game.wasm.psym')
        stats = write_psym(shipped_path, out, debug_wasm=debug_path, log=lambda *_: None)
        text = open(out).read()
        shipped = Module(shipped_path)
        first = instructions(shipped.data, shipped.funcs[1][1], shipped.funcs[1][2])
        expect(text.startswith(f'MODULE Wasm wasm32 {module_id(shipped_bytes)} Game.wasm\n'), 'MODULE: os, arch, the id from the shipped .wasm, the name')
        expect('FILE 0 /Engine/Source/T.cpp' in text, 'FILE: the line table file under the unit\'s folder')
        expect(f'FUNC {shipped.funcs[1][1]:x} {shipped.funcs[1][2] - shipped.funcs[1][1]:x} 0 Inner(int)' in text, 'FUNC: the shipped body, the link\'s name')
        expect(stats['functions_matched'] == 1 and stats['functions_identical'] == 1, f'the debug .wasm\'s locals in another order are matched instruction by instruction ({stats})')
        p = Psym(out)
        hit = p.lookup(first[1] + 1)
        expect(hit and hit[0] == 'Inner(int)' and hit[3] == 11, f'an offset inside the second instruction: Inner(int), line 11 ({hit})')
        hit = p.lookup(first[4])
        expect(hit and hit[3] == 12, f'the shipped offsets of the later instructions: line 12 ({hit})')
        expect(p.lookup(shipped.funcs[0][1] + 1)[0] == 'Outer', 'a function without DWARF: FUNC only')
        expect(p.lookup(shipped.code_offset) is None, 'the Code section\'s count is in no function')
        problems = _breakpad_problems(text)
        expect(not problems, f'with lines: the Breakpad format (FILE records, then FUNC and its line records) {problems}')
        expect(re.search(rf'^FUNC {shipped.funcs[1][1]:x} [0-9a-f]+ 0 Inner\(int\)\n(?:[0-9a-f]+ [0-9a-f]+ \d+ \d+\n)*'
                         rf'{first[1]:x} [0-9a-f]+ 11 0\n', text, re.M),
               'with lines: under its FUNC, a line record <addr> <size> <line> <filenum> naming FILE 0')
        functions_only = os.path.join(d, 'Functions.wasm.psym')
        write_psym(shipped_path, functions_only, log=lambda *_: None)
        only = open(functions_only).read()
        problems = _breakpad_problems(only)
        expect(not problems and only.count('FUNC ') == 2, f'functions only: MODULE, FUNC records, the Breakpad format {problems}')
        expect(Psym(functions_only).lookup(first[1] + 1)[2:] == ('Game.wasm', 0), 'functions only: no source line (line 0)')
        spans = [(f[0], f[1]) for f in Psym(out).funcs]
        expect(all(a + s == spans[k + 1][0] for k, (a, s) in enumerate(spans[:-1])), f'each FUNC reaches the next one (no gap for the encoder to fill): {spans}')
        files_used = sorted({int(x) for x in re.findall(r'^FILE (\d+) ', text, re.M)})
        expect(files_used == list(range(len(files_used))), f'FILE numbers are consecutive from 0: {files_used}')
        bad = bytearray(shipped_bytes)
        i = bad.index(b'\x41\x80\x01')
        bad[i + 1] = 0x81
        open(shipped_path, 'wb').write(bytes(bad))
        try:
            write_psym(shipped_path, out, debug_wasm=debug_path)
            expect(False, 'a debug .wasm from another link stops the tool')
        except ValueError as e:
            expect('is not from the link' in str(e), f'a debug .wasm from another link stops the tool ({e})')
    print('all passed' if ok else 'FAILED')
    return 0 if ok else 1


def main():
    # (paths in the statistics can hold characters a redirected console's encoding lacks)
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(errors='replace')
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--wasm', help='the shipped .wasm (the staged one)')
    ap.add_argument('--debug-wasm', help='the same link\'s debug .wasm, with DWARF (<Game>.wasm.debug.wasm)')
    ap.add_argument('--symbols', help='the same link\'s symbol map (<Game>.js.symbols): the names when no name section has them')
    ap.add_argument('-o', '--out', help='the .psym to write (default: <wasm>.psym)')
    ap.add_argument('--module-name', help='the MODULE name (default: the .wasm\'s file name)')
    ap.add_argument('--lookup', metavar='PSYM', help='resolve offsets (hex) or a crash report\'s frames with a .psym')
    ap.add_argument('--module-id', metavar='WASM', help='print the MODULE id of a shipped .wasm')
    ap.add_argument('--self-test', action='store_true')
    ap.add_argument('rest', nargs='*')
    a = ap.parse_args()
    if a.self_test:
        return self_test()
    if a.module_id:
        print(module_id(open(a.module_id, 'rb').read()))
        return 0
    if a.lookup:
        p = Psym(a.lookup)
        for arg in a.rest:
            for frame_module, offset in report_offsets(arg):
                # (a frame of another module is not this .psym's)
                hit = None if frame_module and p.module and frame_module.lower() != p.module[-1].lower() else p.lookup(offset)
                if hit is None:
                    print(f'0x{offset:x} ?')
                elif hit[2] is None:
                    print(f'0x{offset:x} {hit[0]} + 0x{offset - hit[1]:x}')
                else:
                    print(f'0x{offset:x} {hit[0]} + 0x{offset - hit[1]:x} [{hit[2]}:{hit[3]}]')
        return 0
    if not a.wasm:
        ap.print_usage()
        return 2
    out = a.out or a.wasm + '.psym'
    try:
        stats = write_psym(a.wasm, out, a.debug_wasm, a.symbols, a.module_name)
    except (OSError, ValueError) as e:
        print(f'wasm_psym: error: {e}', file=sys.stderr)
        return 1
    print('wasm_psym: ' + ', '.join(f'{k} {v}' for k, v in stats.items()) + f' -> {out}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
