# Copyright Epic Games, Inc. All Rights Reserved.
"""Builds Catch2 (the low-level test framework, Engine/Source/ThirdParty/Catch2/<version>) for Wasm: the library the Catch2
module links on this platform, <this folder>/<version>/lib/release/libCatch2.a (Catch2.build.cs: a platform extension's
Catch2Root, "release", libCatch2.a), or with --config debug lib/debug/libCatch2d.a, which Debug test targets link
(TestTargetRules sets bDebugBuildsActuallyUseDebugCRT). Both are checked in, each with a BuildInfo.txt beside it that this
script writes: the em++ version and the exact compile flags it used.

  python BuildForWasm.py [--emsdk <emsdk root>] [--version v3.11.0] [--config release|debug] [--jobs N]

The emsdk root defaults to WASM_EMSDK_ROOT, else EMSDK, else C:/emsdk.

Compiles every src/catch2/**/*.cpp except internal/catch_main.cpp (LowLevelTestsRunner has its own main) with
`em++ --cflags -pthread -m64 -fexceptions` (the flags a module with exceptions gets in a target with
WasmPlatform.bCatchExceptions: Catch2 throws on a failed REQUIRE) plus -std=c++20 and -O2 -DNDEBUG (debug: -O0 -g), against the
engine's copy of the sources and its generated catch_user_config.hpp (no CMake needed), then archives them with emar. The archive
is deterministic (emar D). -ffile-prefix-map rewrites the source and emsdk roots to fixed names, so neither the builder's
workspace path (Catch2's __FILE__ source locations, debug info) nor its emsdk path ends up in the library.
"""
import argparse
import glob
import os
import shlex
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ENGINE = os.path.normpath(os.path.join(HERE, "..", "..", "..", "..", ".."))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--emsdk", default=os.environ.get("WASM_EMSDK_ROOT") or os.environ.get("EMSDK") or "C:/emsdk")
    ap.add_argument("--version", default="v3.11.0")
    ap.add_argument("--config", choices=["release", "debug"], default="release")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    a = ap.parse_args()
    # Compiles run from the source folder, so a relative emsdk root is made absolute first
    a.emsdk = os.path.abspath(a.emsdk)

    src = os.path.join(ENGINE, "Source", "ThirdParty", "Catch2", a.version, "src")
    out_dir = os.path.join(HERE, a.version, "lib", a.config)
    obj_dir = os.path.join(ENGINE, "Intermediate", "Catch2Wasm", a.version, a.config)
    emscripten = os.path.join(a.emsdk, "upstream", "emscripten")
    ext = ".exe" if os.name == "nt" else ""

    def tool(name):
        # An emsdk on Windows has .bat launchers; some builds of it (AutoSDK's) have .exe ones
        if os.name != "nt":
            return os.path.join(emscripten, name)
        exe = os.path.join(emscripten, name + ".exe")
        return exe if os.path.exists(exe) else os.path.join(emscripten, name + ".bat")

    empp, emar = tool("em++"), tool("emar")
    env = dict(os.environ, EMSDK=a.emsdk, EM_CONFIG=os.path.join(a.emsdk, ".emscripten"), EMCC_SKIP_SANITY_CHECK="1")
    pythons = glob.glob(os.path.join(a.emsdk, "python", "*", "python" + ext))
    if pythons:
        env["EMSDK_PYTHON"] = pythons[0]
    env["PATH"] = os.pathsep.join([emscripten, os.path.join(a.emsdk, "upstream", "bin")] +
                                  [os.path.dirname(p) for p in pythons[:1]] + [env.get("PATH", "")])

    cflags = shlex.split(subprocess.run([empp, "--cflags", "-pthread", "-m64", "-fexceptions"], env=env, capture_output=True,
                                        text=True, check=True).stdout)
    if "-fignore-exceptions" in cflags:
        sys.exit("em++ --cflags -fexceptions still gave -fignore-exceptions")
    optimize = ["-O2", "-DNDEBUG"] if a.config == "release" else ["-O0", "-g"]
    # Both separators: clang matches the prefix as a string, and paths reach it either way on Windows
    prefix_maps = []
    for root, name in ((src, "Catch2/" + a.version + "/src"), (os.path.normpath(a.emsdk), "emsdk")):
        for spelling in dict.fromkeys((root, root.replace("\\", "/"), root.replace("/", "\\"))):
            prefix_maps.append(f"-ffile-prefix-map={spelling}={name}")
    flags = cflags + ["-pthread", "-m64", "-fexceptions", "-std=c++20", *optimize, *prefix_maps, "-I" + src]

    sources = sorted(p for p in glob.glob(os.path.join(src, "catch2", "**", "*.cpp"), recursive=True)
                     if os.path.basename(p) != "catch_main.cpp")
    if not sources:
        sys.exit(f"no Catch2 sources under {os.path.join(src, 'catch2')} (a version with the v3 layout is needed)")
    os.makedirs(obj_dir, exist_ok=True)
    os.makedirs(out_dir, exist_ok=True)

    def compile_one(path):
        rel = os.path.relpath(path, src)
        obj = os.path.join(obj_dir, rel.replace(os.sep, "_").replace("/", "_") + ".o")
        # Run from the source root so the debug info's compilation directory is mapped too
        r = subprocess.run([empp, *flags, "-c", path, "-o", obj], env=env, capture_output=True, text=True, cwd=src)
        return obj, r.returncode, r.stdout + r.stderr, rel

    with ThreadPoolExecutor(max_workers=max(1, a.jobs)) as pool:
        results = list(pool.map(compile_one, sources))
    failed = [r for r in results if r[1] != 0]
    for _, _, text, rel in failed:
        print(f"FAILED {rel}\n{text}")
    if failed:
        return 1

    lib = os.path.join(out_dir, "libCatch2.a" if a.config == "release" else "libCatch2d.a")
    # Archived next to it, then moved over it: a failed archive leaves the previous library in place
    new_lib = lib + ".new"
    if os.path.exists(new_lib):
        os.remove(new_lib)
    objs = sorted(r[0] for r in results)
    subprocess.run([emar, "rcsD", new_lib, *objs], env=env, check=True)
    os.replace(new_lib, lib)

    version = subprocess.run([empp, "--version"], env=env, capture_output=True, text=True, check=True).stdout.splitlines()[0]

    def portable(arg):
        for root, name in ((src, "<catch2 src>"), (os.path.normpath(a.emsdk), "<emsdk>")):
            for spelling in (root, root.replace("\\", "/"), root.replace("/", "\\")):
                arg = arg.replace(spelling, name)
        return arg

    info = os.path.join(out_dir, "BuildInfo.txt")
    with open(info, "w", newline="\n") as f:
        f.write(f"Built by BuildForWasm.py --version {a.version} --config {a.config}\n")
        f.write(f"{version}\n")
        f.write("em++ " + " ".join(shlex.quote(portable(x)) for x in flags) + " -c <source> -o <object>\n")
        f.write(f"emar rcsD {os.path.basename(lib)} <{len(objs)} objects, sorted>\n")
    print(f"built {lib}: {len(objs)} objects, {os.path.getsize(lib)} bytes; {info}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
