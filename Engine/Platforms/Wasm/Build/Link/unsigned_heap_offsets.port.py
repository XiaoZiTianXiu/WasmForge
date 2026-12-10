# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

# An emscripten port with no library, passed to every Wasm link (WasmToolChain.cs). Its linker_setup turns on emscripten's
# own 2 GB heap addressing, CAN_ADDRESS_2GB, for a wasm64 link lowered to 32-bit memory (-sMEMORY64=2) whose maximum heap is
# over 2 GB, the test emscripten applies to a wasm32 link.
#
# Why: emscripten sets CAN_ADDRESS_2GB itself only when MEMORY64 is 0 and MAXIMUM_MEMORY is over 2 GB (tools/link.py), and a
# link cannot pass it (an internal setting). Without it the lowered glue indexes the heap views with a signed shift,
# HEAP32[(ptr + 8) >> 2] (getHeapOffset, src/parseTools.mjs): at an address of 2 GB or more the index is negative, a read
# gives undefined and a write is dropped. With it, emscripten generates the unsigned form, >>>, and its post-link pass
# (unsignPointers) also unsigns the heap indices of hand-written library and EM_JS code, as it does for a wasm32 heap over
# 2 GB. Ports' linker_setup runs after emscripten decides the flag and before it generates the glue (link.py,
# phase_calculate_system_libraries), and reads the link's final settings, so -sMEMORY64 or -sMAXIMUM_MEMORY from any of the
# link's arguments is honoured.
#
# JavaScript that reaches the heap: on wasm64 emscripten turns a 64-bit value into a Number only for a 'p' parameter of a JS
# library function with a __sig, a 'j' parameter of one that also sets __i53abi, an EM_ASM pointer argument, a pointer read
# from the heap (makeGetValue, or getValue with '*'), and the pointer an export returns when the export is in emscripten's
# signature list (tools/native_sigs.py) or in SIGNATURE_CONVERSIONS. Those Numbers are non-negative, so the unsigned form
# gives the same index below 2 GB and the right one above it. Every other 64-bit value arrives as a BigInt: EM_JS pointer
# and 64-bit parameters, an EM_ASM argument of type long, size_t or int64, a 'j' parameter without __i53abi, a pointer or
# 64-bit parameter of a function without a __sig, the pointer any other export returns, and HEAP64 or getValue 'i64' reads.
# This port turns unsignPointers on for MEMORY64=2, which emscripten itself never does, and the pass assumes Number
# pointers: a heap index written with a BigInt (HEAPU8[Ptr], getValue(Ptr, 'i8')) now throws, because the pass makes it
# Ptr >>> 0. So that code takes addresses as double, or converts them with Number(), before indexing a heap view
# (identifiers named heap or HEAP count too, so no other object takes those names) or passing them to a runtime helper
# (UTF8ToString, getValue, ...), and never shifts an address with >>: the pass unsigns only the outermost shift of a heap
# index, so (Ptr >> 2) + i stays signed above 2 GB, and it does not reach Atomics indices. Dividing by the element size
# (HEAP32[Ptr / 4]) is right at any address, >>> below 4 GB (every link this port acts on). Docs/GettingStarted.md (Known
# limitations) gives the rule for game code.
#
# Limits: emcc --post-link and SIDE_MODULE links never run ports, so their glue keeps the signed form. Two emscripten
# library sites test the flag before MEMORY64 and would mishandle Memory64's BigInt values (libglemu.js fromPtr and
# libdylink.js's em_asm range, linked only with MAIN_MODULE), so a link with LEGACY_GL_EMULATION or MAIN_MODULE fails
# here. SAFE_HEAP's index check (runtime_safe_heap.js) and MINIMAL_RUNTIME (postamble_minimal.js) read the flag too; UE's
# links use neither. The refusals guard only the flag this port sets: when emscripten has already set CAN_ADDRESS_2GB
# itself, the port does nothing (no refusal, no line). The port reads only public settings until a link needs it, so an
# emsdk that renames an internal setting or a tools module fails only those links.
#
# Upstream, the fix is tools/link.py setting CAN_ADDRESS_2GB for every MEMORY64 other than 1 (`settings.MEMORY64 != 1` in
# place of `not settings.MEMORY64`), with libglemu.js and libdylink.js testing MEMORY64 first; it brings the same EM_JS
# BigInt rule upstream. Once the emsdk has it, link.py sets the flag before this port runs (with the same over-2 GB test the
# port applies), so the port does nothing, prints no line, and can be removed.

TWO_GIB = 2 * 1024 * 1024 * 1024


def get(ports, settings, shared):
    return []


def clear(ports, settings, shared):
    pass


def show():
    return 'unsigned_heap_offsets: 2 GB heap addressing for lowered Memory64 links (no library)'


def linker_setup(ports, settings):
    # Public settings first: only a lowered link with a maximum heap over 2 GB reads the internal flag or loads diagnostics
    if settings.MEMORY64 != 2 or settings.MAXIMUM_MEMORY <= TWO_GIB:
        return
    if getattr(settings, 'CAN_ADDRESS_2GB', 0):
        return
    for name in ('LEGACY_GL_EMULATION', 'MAIN_MODULE'):
        if getattr(settings, name, 0):
            from tools import diagnostics
            diagnostics.error(f'unsigned_heap_offsets: -s{name} is not supported with a lowered Memory64 maximum heap '
                              'over 2 GB (emscripten tests CAN_ADDRESS_2GB before MEMORY64 there)')
    settings.CAN_ADDRESS_2GB = 1
    # Rounded up to whole MB, so a maximum just over 2 GB never prints as 2048 MB
    print(f'unsigned_heap_offsets: 2 GB heap addressing on (lowered Memory64, maximum heap '
          f'{-(-settings.MAXIMUM_MEMORY // (1024 * 1024))} MB)')
