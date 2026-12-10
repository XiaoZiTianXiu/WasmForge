#!/usr/bin/env python3
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""The Wasm link of a target that keeps DWARF for its crash symbols (WasmTargetRules.bPsymLines, WasmToolChain.cs): runs em++,
then gives the .wasm the code bytes the same link writes without DWARF.

    python dwarf_post_link.py --wasm <Game>.wasm --debug-wasm <Game>.wasm.debug.wasm --wasm-opt <wasm-opt> [--keep-names] -- <em++> <args>

Why: em++ -gseparate-dwarf moves the DWARF into <Game>.wasm.debug.wasm, but keeps it through the Binaryen passes the link runs
(the Memory64 lowering, -sMEMORY64=2; duplicate function elimination), and while DWARF is there Binaryen writes each
function's locals in their original order, to keep the DWARF valid. Without DWARF (the link emscripten runs otherwise strips
it before Binaryen) it groups the locals by type: the same instructions, other local indices, so other code bytes. Once em++
is done the .wasm holds no DWARF, and a plain Binaryen read and write groups the locals again: the .wasm is then the one the
link without DWARF writes (Lyra Development: the same file, Docs/CrashReporting.md). The debug .wasm keeps the code its DWARF
describes; Build/Tools/deploy/wasm_psym.py matches the two function by function when it writes the .psym.

em++'s external_debug_info section (the debug file's name, for a browser's debugger) goes too: the debug file is never served.
Binaryen keeps the module's features from its target_features section; a module without one (an optimizing link strips it)
is read with every feature and written without the section. Stdlib only.
"""
import argparse
import os
import subprocess
import sys

# Binaryen's note for the duplicate function elimination em++ asks for (-WasmDFE): the DWARF of a merged function is the kept
# copy's, which the .psym uses as it is
QUIET = ("running pass 'duplicate-function-elimination' which is not fully compatible with DWARF",)


def leb(d, p):
    v = s = 0
    while True:
        b = d[p]
        p += 1
        v |= (b & 0x7f) << s
        s += 7
        if b < 0x80:
            return v, p


def sections(d):
    """(id, custom name, start of the section, start of its contents, end)"""
    if d[:4] != b'\0asm':
        raise ValueError('not a wasm module')
    out, p = [], 8
    while p < len(d):
        sid = d[p]
        size, q = leb(d, p + 1)
        name = ''
        if sid == 0:
            n, r = leb(d, q)
            name = d[r:r + n].decode('utf-8', 'replace')
        out.append((sid, name, p, q, q + size))
        p = q + size
    return out


def bodies(d, secs):
    # (views into the module, one at a time: no copy of the code)
    code = [s for s in secs if s[0] == 10]
    if not code:
        return
    view = memoryview(d)
    count, p = leb(d, code[0][3])
    for _ in range(count):
        n, b = leb(d, p)
        yield view[b:b + n]
        p = b + n


def run_emxx(cmd):
    """em++, its output passed on (but for QUIET's lines)"""
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace')
    quieted = 0
    for line in proc.stdout:
        if any(q in line for q in QUIET):
            quieted += 1
            continue
        sys.stdout.write(line)
    rc = proc.wait()
    if quieted:
        print(f'dwarf_post_link: Binaryen noted {quieted} time(s) that duplicate function elimination is not fully compatible with '
              'DWARF (a merged function keeps the DWARF of the copy that stays)')
    return rc


def main():
    # (em++'s output passed on as text: a character the console's code page lacks is replaced, not an error)
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(errors='replace')
    argv = sys.argv[1:]
    if '--' not in argv:
        print('dwarf_post_link: usage: dwarf_post_link.py --wasm W --debug-wasm D --wasm-opt O [--keep-names] -- <em++> <args>', file=sys.stderr)
        return 2
    split = argv.index('--')
    ap = argparse.ArgumentParser()
    ap.add_argument('--wasm', required=True)
    ap.add_argument('--debug-wasm', required=True)
    ap.add_argument('--wasm-opt', required=True)
    ap.add_argument('--keep-names', action='store_true', help='the link keeps the name section (-WasmKeepNames)')
    a = ap.parse_args(argv[:split])
    rc = run_emxx(argv[split + 1:])
    if rc:
        # (what a failed em++ left goes, so the next build links again)
        remove_outputs(a)
        return rc
    src, out = a.wasm + '.dwarf-link.tmp', a.wasm + '.dwarf-link.out.tmp'
    try:
        data = open(a.wasm, 'rb').read()
        secs = sections(data)
        left = [s[1] for s in secs if s[0] == 0 and s[1].startswith('.debug')]
        if left:
            raise ValueError(f'em++ left DWARF in it ({", ".join(left)})')
        if not os.path.isfile(a.debug_wasm):
            raise ValueError(f'em++ wrote no {os.path.basename(a.debug_wasm)} beside it')
        has_features = any(s[0] == 0 and s[1] == 'target_features' for s in secs)
        view = memoryview(data)   # (the sections joined from views: one copy, not one per section)
        stripped = b''.join([view[:8]] + [view[s[2]:s[4]] for s in secs if not (s[0] == 0 and s[1] == 'external_debug_info')])
        del view
        open(src, 'wb').write(stripped)
        cmd = [a.wasm_opt, src, '-o', out]
        if a.keep_names:
            cmd.append('-g')
        if not has_features:
            cmd += ['--all-features', '--strip-target-features']
        result = subprocess.run(cmd, capture_output=True, text=True, errors='replace')
        noise = [l for l in (result.stdout + result.stderr).splitlines() if l.strip() and 'no passes specified' not in l]
        if result.returncode:
            raise ValueError(f'{os.path.basename(a.wasm_opt)} failed ({result.returncode}): ' + ' | '.join(noise[-5:]))
        for line in noise:
            print(f'dwarf_post_link: {os.path.basename(a.wasm_opt)}: {line}')
        new = open(out, 'rb').read()
        new_secs = sections(new)
        # the same sections in the same order (a name section only with --keep-names): Binaryen rewrote the code, nothing else
        want = [(s[0], s[1]) for s in sections(stripped) if a.keep_names or not (s[0] == 0 and s[1] == 'name')]
        if [(s[0], s[1]) for s in new_secs] != want:
            raise ValueError(f'{os.path.basename(a.wasm_opt)} wrote other sections: {[(s[0], s[1]) for s in new_secs]} for {want}')
        # (counted as the bodies are compared, without a copy of every body)
        changed = total = 0
        for x, y in zip(bodies(data, secs), bodies(new, new_secs)):
            total += 1
            changed += x != y
        del data, new, stripped
        os.replace(out, a.wasm)
    except BaseException as e:   # (IndexError: a module cut short; also an interrupt or MemoryError, which then goes on up)
        print(f'dwarf_post_link: error: {a.wasm}: {e or type(e).__name__}', file=sys.stderr)
        # em++'s outputs go too, so the next build links again instead of keeping a .wasm this step did not finish
        remove_outputs(a)
        if not isinstance(e, (OSError, ValueError, IndexError)):
            raise
        return 1
    finally:
        # the temporary copies, whatever stopped the rewrite (wasm-opt missing included)
        for tmp in (src, out):
            if os.path.exists(tmp):
                os.remove(tmp)
    print(f'dwarf_post_link: {os.path.basename(a.wasm)}: {changed} of {total} function bodies written as the link without '
          f'DWARF writes them (locals grouped by type); DWARF in {os.path.basename(a.debug_wasm)}')
    return 0


def remove_outputs(a):
    for done in (a.wasm, os.path.splitext(a.wasm)[0] + '.js', a.debug_wasm):
        try:
            os.remove(done)
        except OSError:
            pass


if __name__ == '__main__':
    sys.exit(main())
