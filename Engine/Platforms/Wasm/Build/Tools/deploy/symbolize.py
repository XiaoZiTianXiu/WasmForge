#!/usr/bin/env python3
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Name the wasm frames of a Wasm stack trace. Emscripten's <game>.js.symbols (staged into
<archive>/Wasm-Debug by UAT, every configuration) maps function indices to names ("123:FEngineLoop::Tick()"); a browser stack
names frames as wasm-function[123], $func123, or <url>.wasm:wasm-function[123]:0x1a2b. Works on a crash report as the page
uploads it (Docs/CrashReporting.md): the CrashReportClient upload body (zlib, CR1 container) or its CrashContext.runtime-xml
(or a folder holding it), the page's JSON report (its message, lines and callstack), or any text.

    python symbolize.py --symbols <Game>.js.symbols [--wasm <Game>.wasm] <upload body | CrashContext.runtime-xml | folder | report.json | stack.txt | ->
    python symbolize.py --self-test

A crash context's portable call stack (<PCallStack>: module, base 0, the frame's byte offset in the module) is named too when
--wasm gives the module (its code section maps an offset to the function that holds it). Stdlib only; reads files, writes the
named text to stdout.
"""
import argparse
import bisect
import html
import json
import os
import re
import struct
import sys
import tempfile
import time
import zlib

FRAME = re.compile(r'wasm-function\[(\d+)\]|\$func(\d+)\b')
PORTABLE = re.compile(r'^([ \t]*\S+[ \t]+0x([0-9a-fA-F]{16})[ \t]+\+[ \t]+([0-9a-fA-F]+))[ \t\r]*$', re.M)   # (one line each: no \s, which crosses lines)
CONTEXT_FILE = 'CrashContext.runtime-xml'


def load_symbols(path):
    table = {}
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            index, sep, name = line.rstrip('\n').partition(':')
            if sep and index.isdigit():
                table[int(index)] = name
    return table


def _leb(data, at):
    value = shift = 0
    while True:
        byte = data[at]
        at += 1
        value |= (byte & 0x7f) << shift
        shift += 7
        if byte < 0x80:
            return value, at


def _skip_reftype(data, p):
    """A reference type: one byte, or (ref / ref null) 0x64/0x63 followed by its heap type (a signed LEB)"""
    kind, p = data[p], p + 1
    if kind in (0x63, 0x64):
        _, p = _leb(data, p)
    return p


class CodeRanges(list):
    """(body start, function index, body end) per function, sorted, with the starts kept for the lookup"""
    def __init__(self, items):
        super().__init__(items)
        self.starts = [r[0] for r in self]


def load_code_ranges(path):
    """The module's function bodies (after each body's size) as sorted (start offset, function index, end offset): a code
    offset's function is the body that holds it (indices count the imported functions first, as wasm-function[N] does)"""
    data = open(path, 'rb').read()
    if data[:4] != b'\0asm':
        raise ValueError(f'{path} is not a wasm module')
    at, imported, ranges = 8, 0, []
    while at < len(data):
        section, at = data[at], at + 1
        size, at = _leb(data, at)
        end = at + size
        if section == 2:  # imports: count the functions
            count, p = _leb(data, at)
            for _ in range(count):
                for _ in range(2):
                    n, p = _leb(data, p)
                    p += n
                kind, p = data[p], p + 1
                if kind == 0:
                    imported += 1
                    _, p = _leb(data, p)
                elif kind == 1:  # table: reftype, limits
                    p = _skip_reftype(data, p)
                    flags, p = _leb(data, p)
                    _, p = _leb(data, p)
                    if flags & 1:
                        _, p = _leb(data, p)
                elif kind == 2:  # memory: limits
                    flags, p = _leb(data, p)
                    _, p = _leb(data, p)
                    if flags & 1:
                        _, p = _leb(data, p)
                elif kind == 3:  # global: valtype (a reference type can take more than a byte), mutability
                    p = _skip_reftype(data, p) + 1
                elif kind == 4:  # tag: attribute, type
                    p += 1
                    _, p = _leb(data, p)
        elif section == 10:  # code
            count, p = _leb(data, at)
            for index in range(count):
                body, q = _leb(data, p)
                ranges.append((q, imported + index, q + body))
                p = q + body
        at = end
    out = CodeRanges(ranges)
    out.module = os.path.basename(path)
    return out


def module_of(ranges):
    return getattr(ranges, 'module', None)


def function_at(ranges, offset):
    """The function whose body holds the offset, or None (an offset outside every body: another module's, or no code)"""
    starts = ranges.starts if isinstance(ranges, CodeRanges) else [r[0] for r in ranges]
    i = bisect.bisect_right(starts, offset) - 1
    return ranges[i][1] if i >= 0 and offset < ranges[i][2] else None


def symbolize(text, table, module=None):
    """wasm-function[N] frames, each followed by its name; with module, a frame whose URL names another .wasm is left as it is
    (function indices are per module)"""
    def name(m):
        if module:
            named = re.search(r'([^/\s()@]+\.wasm)(?:\?[^\s)]*?)?:$', m.string[max(0, m.start() - 512):m.start()], re.I)
            if named and named.group(1).lower() != module.lower():
                return m.group(0)
        index = int(m.group(1) or m.group(2))
        found = table.get(index)
        return f'{m.group(0)} {found}' if found else m.group(0)
    return FRAME.sub(name, text)


def symbolize_portable(text, table, ranges):
    """<PCallStack> lines ("Module 0x<base> + <offset>"): each followed by its function (index and name) when --wasm is given"""
    if not ranges:
        return text

    def name(m):
        # (a frame of another module is not this module's function)
        frame_module = m.group(1).split()[0]
        # (case-insensitive: a Windows path to the same file can have other case)
        if module_of(ranges) and frame_module.lower() != module_of(ranges).lower():
            return m.group(1)
        index = function_at(ranges, int(m.group(2), 16) + int(m.group(3), 16))
        if index is None:
            return m.group(1)
        return f'{m.group(1)} wasm-function[{index}] {table.get(index, "?")}'
    return PORTABLE.sub(name, text)


def _unescape(text):
    # (the named entities and numeric character references, &#10; and &#x0A;)
    return html.unescape(text)


def _field(xml, tag, last=False):
    # (a linear scan: the regex '<T>(.*?)</T>' went quadratic on an upload of many unclosed opening tags)
    opening, closing = f'<{tag}>', f'</{tag}>'
    found, at = None, 0
    while True:
        start = xml.find(opening, at)
        if start < 0:
            break
        end = xml.find(closing, start + len(opening))
        if end < 0:
            break
        found = xml[start + len(opening):end]
        if not last:
            break
        at = end + len(closing)
    return _unescape(found) if found is not None else ''


def symbolize_context(xml, table, ranges):
    """A CrashContext.runtime-xml as a short readable report: what crashed, then the named call stack and portable frames"""
    # (the page's Wasm.Module, the staged file's name, comes after the engine's)
    module = _field(xml, 'Wasm.Module', last=True) or module_of(ranges) or None
    lines = [f'{key}: {symbolize(_field(xml, key), table, module)}' for key in ('CrashGUID', 'CrashType', 'ErrorMessage', 'GameName', 'BuildConfiguration', 'EngineVersion',
                                                      'Wasm.ContextSource', 'Wasm.Module', 'Wasm.Symbols') if _field(xml, key)]
    lines += ['', 'CallStack:', symbolize(_field(xml, 'CallStack').strip(), table, module)]
    portable = _field(xml, 'PCallStack').strip('\r\n')
    if portable:
        lines += ['', 'PCallStack:', symbolize_portable(portable, table, ranges)]
    js = _field(xml, 'Wasm.JsStack')
    if js:
        lines += ['', 'Wasm.JsStack:', symbolize(js, table, module)]
    return '\n'.join(lines)


MAX_INFLATED = 16 << 20


def _is_zlib(raw):
    """A zlib stream's two-byte header (deflate, a 32 KB window or less, the check bits): not just a leading 'x'"""
    return len(raw) >= 2 and raw[0] & 0x0f == 8 and raw[0] >> 4 <= 7 and (raw[0] << 8 | raw[1]) % 31 == 0


class InflateTooLarge(ValueError):
    """A zlib body that expands past MAX_INFLATED: refused, never read as text"""


def _inflate(raw):
    """zlib.decompress with a limit: a crash upload expands to a few MB, so one past MAX_INFLATED is refused"""
    d = zlib.decompressobj()
    data = d.decompress(raw, MAX_INFLATED)
    if d.unconsumed_tail:
        raise InflateTooLarge(f'the upload body expands past {MAX_INFLATED >> 20} MB: not a crash report')
    if not d.eof:   # (no end of stream: the body is cut short, and its checksum was never checked)
        raise ValueError('the upload body is cut short (its zlib stream does not end)')
    return data


def read_container(raw):
    """CrashReportClient's upload (CrashUpload.cpp): zlib over 'CR1', two 260-character ANSI arrays, sizes, then each file.
    Returns (folder, {name: bytes})"""
    data = _inflate(raw) if _is_zlib(raw) else raw
    if data[:3] != b'CR1':
        raise ValueError('not a CR1 crash report container')
    at = 3

    def int32():
        nonlocal at
        (value,) = struct.unpack_from('<i', data, at)
        at += 4
        return value

    def array():
        nonlocal at
        n = int32()
        if n < 0 or at + n > len(data):
            raise ValueError(f'the CR1 container is cut short (an array of {n} bytes at {at} of {len(data)})')
        value = data[at:at + n]
        at += n
        return value

    folder = array().rstrip(b'\0').decode('latin-1')
    array()
    int32()
    files = {}
    for _ in range(int32()):
        int32()
        name = array().rstrip(b'\0').decode('latin-1')
        files[name] = array()
    return folder, files


def symbolize_input(data, table, ranges=None):
    if isinstance(data, bytes):
        container = None
        # A container: 'CR1' and its folder's 260-character array, or a zlib stream that inflates (an error after that is the
        # container's and is reported); text that only starts like one is read as text
        raw_cr1 = data[:3] == b'CR1' and len(data) >= 7 and struct.unpack_from('<i', data, 3)[0] >= 260
        inflated = None
        if not raw_cr1 and _is_zlib(data):
            try:
                inflated = _inflate(data)
            except InflateTooLarge:
                raise
            except (ValueError, zlib.error):
                inflated = None
        if raw_cr1 or (inflated is not None and inflated[:3] == b'CR1'):
            container = read_container(data if raw_cr1 else inflated)
        if container:
            folder, files = container
            context = files.get(CONTEXT_FILE, b'').decode('utf-8', 'replace')
            return f'Report: {folder} ({", ".join(files)})\n' + symbolize_context(context, table, ranges)
        data = data.decode('utf-8', 'replace')
    # a JSON report first: its context field holds the XML too
    report = None
    if data.lstrip().startswith('{'):
        try:
            report = json.loads(data)
        except ValueError:
            report = None
    if report is None:
        if '<FGenericCrashContext>' in data:
            return symbolize_context(data, table, ranges)
        return symbolize(data, table, module_of(ranges))
    if isinstance(report, dict):
        # (the report's module: its context's Wasm.Module, else --wasm's)
        module = (_field(report['context'], 'Wasm.Module', last=True) if isinstance(report.get('context'), str) else '') or module_of(ranges) or None
        for key in ('message', 'callstack'):
            if isinstance(report.get(key), str):
                report[key] = symbolize(report[key], table, module)
        if isinstance(report.get('lines'), list):
            report['lines'] = [symbolize(l, table, module) if isinstance(l, str) else l for l in report['lines']]
        if isinstance(report.get('context'), str):
            # (the context stays as it was, so other tools still read its frames; the named version beside it)
            report['context_symbolized'] = symbolize_context(report['context'], table, ranges)
        return json.dumps(report, indent=1)
    return symbolize(data, table, module_of(ranges))


def read_input(path):
    if path == '-':
        return sys.stdin.buffer.read()
    if os.path.isdir(path):
        path = os.path.join(path, CONTEXT_FILE)
    with open(path, 'rb') as f:
        return f.read()


def _tiny_wasm():
    """A module with one imported function and two defined ones (indices 1 and 2), for the self-test"""
    def vec(items):
        return bytes([len(items)]) + b''.join(items)

    def section(sid, payload):
        return bytes([sid, len(payload)]) + payload
    types = section(1, vec([b'\x60\x00\x00']))
    imports = section(2, vec([b'\x01m\x01f\x00\x00']))
    funcs = section(3, vec([b'\x00', b'\x00']))
    body = b'\x00\x01\x01\x0b'  # no locals, nop, nop, end
    code = section(10, vec([bytes([len(body)]) + body, bytes([len(body)]) + body]))
    return b'\0asm\x01\0\0\0' + types + imports + funcs + code


def self_test():
    ok = True

    def expect(hit, what):
        nonlocal ok
        ok &= hit
        print(('pass' if hit else 'FAIL') + ' ' + what)
    # fields: the first or the last of a tag; an upload of many unclosed opening tags reads in linear time
    two = '<A>one</A><B>x</B><A>t&amp;wo</A>'
    expect(_field(two, 'A') == 'one' and _field(two, 'A', last=True) == 't&wo' and _field(two, 'C') == '' and _field('<A>open', 'A') == '',
           'a field is the first (or the last) closed <Tag>...</Tag>, unescaped; none for a missing or unclosed tag')
    hostile = '<CrashType>' * 200000
    t0 = time.monotonic()
    expect(_field(hostile, 'CrashType') == '' and time.monotonic() - t0 < 2, 'an upload of 200,000 unclosed opening tags reads in well under 2 s')
    try:
        symbolize_input(zlib.compress(b'CR1' + bytes(MAX_INFLATED + 1024)), {})
        refused = False
    except InflateTooLarge:
        refused = True
    expect(refused, f'an upload that expands past {MAX_INFLATED >> 20} MB is refused, not read as text')
    with tempfile.TemporaryDirectory() as d:
        sym = os.path.join(d, 'Game.js.symbols')
        open(sym, 'w').write('0:main\n1:Inner()\n2:Outer()\n123:FEngineLoop::Tick()\n7:UE::Core::Private::Fatal(char const*)\n')
        table = load_symbols(sym)
        out = symbolize('at Game.wasm:wasm-function[123]:0x1a2b\n    at $func7 (x)\n    at wasm-function[999]', table)
        for want in ('wasm-function[123] FEngineLoop::Tick()', '$func7 UE::Core::Private::Fatal(char const*)', 'wasm-function[999]'):
            expect(want in out, want)
        other = symbolize('at Other.wasm:wasm-function[123]:0x1\n    at Game.wasm:wasm-function[123]:0x1', table, 'Game.wasm')
        expect(other.count('FEngineLoop::Tick()') == 1 and 'Other.wasm:wasm-function[123]:0x1\n' in other, 'a frame of another module is not named from this map')
        two = CodeRanges([(0, 1, 0x10), (0x10, 2, 0x20)])
        two.module = 'Game.wasm'
        both = symbolize_portable('Game.wasm  0x0000000000000000 + 5\n\nGame.wasm  0x0000000000000000 + 15\n', table, two)
        expect(both == 'Game.wasm  0x0000000000000000 + 5 wasm-function[1] Inner()\n\nGame.wasm  0x0000000000000000 + 15 wasm-function[2] Outer()\n',
               f'portable frames: each named on its own line, the lines kept ({both!r})')
        rep = json.loads(symbolize_input(json.dumps({'kind': 'abort', 'message': 'RuntimeError at wasm-function[123]', 'lines': ['x $func7']}), table))
        expect('FEngineLoop::Tick()' in rep['message'] and 'Fatal' in rep['lines'][0], 'an error report JSON is named in its message and lines')
        # a crash context with a portable call stack, named through the module's code section
        wasm = os.path.join(d, 'Game.wasm')
        open(wasm, 'wb').write(_tiny_wasm())
        ranges = load_code_ranges(wasm)
        expect([r[1] for r in ranges] == [1, 2], f'the code section: defined functions 1 and 2 after one import ({ranges})')
        second = ranges[1][0] + 2
        xml = ('<?xml version="1.0" encoding="UTF-8"?>\n<FGenericCrashContext>\n<RuntimeProperties>\n<CrashGUID>UECC-Wasm-00_0000</CrashGUID>\n'
               '<CrashType>Assert</CrashType>\n<ErrorMessage>Assertion failed: x &amp; y</ErrorMessage>\n'
               '<CallStack>at Game.wasm.f (Game.wasm:wasm-function[123]:0x1a2b)</CallStack>\n'
               f'<PCallStack>\nGame.wasm  0x0000000000000000 + {second:x}               \n</PCallStack>\n</RuntimeProperties>\n</FGenericCrashContext>\n')
        named = symbolize_input(xml, table, ranges)
        expect('wasm-function[123] FEngineLoop::Tick()' in named and 'x & y' in named and 'wasm-function[2] Outer()' in named,
               'a CrashContext.runtime-xml: its call stack and its portable frames (with --wasm) are named')
        # the upload body as the page sends it: zlib over the CR1 container
        def arr(b, minimum=0):
            b = b.ljust(max(len(b), minimum), b'\0')
            return struct.pack('<i', len(b)) + b
        entry = struct.pack('<i', 0) + arr(CONTEXT_FILE.encode(), 260) + arr(xml.encode())
        body = b'CR1' + arr(b'UECC-Wasm-00_0000', 260) + arr(b'UECC-Wasm-00_0000.uecrash', 260)
        body += struct.pack('<ii', len(body) + 8 + len(entry), 1) + entry
        named = symbolize_input(zlib.compress(body), table, ranges)
        expect(named.startswith('Report: UECC-Wasm-00_0000') and 'FEngineLoop::Tick()' in named, 'the CrashReportClient upload body (zlib, CR1) is read and named')
    print('all passed' if ok else 'FAILED')
    return 0 if ok else 1


def main():
    # (a report's text can hold characters a redirected console's encoding lacks)
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(errors='replace')
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('input', nargs='?')
    ap.add_argument('--symbols')
    ap.add_argument('--wasm', help='the module, to name a crash context\'s portable frames (code offsets)')
    ap.add_argument('--self-test', action='store_true')
    a = ap.parse_args()
    if a.self_test:
        return self_test()
    if not a.symbols or not a.input:
        ap.print_usage()
        return 2
    ranges = load_code_ranges(a.wasm) if a.wasm else None
    print(symbolize_input(read_input(a.input), load_symbols(a.symbols), ranges))
    return 0


if __name__ == '__main__':
    sys.exit(main())
