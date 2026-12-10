This folder contains code to build UbaStaticStub.bin, a freestanding ELF blob that UbaStaticPatcher injects into statically-linked Linux binaries (Go compile/link, AOSP build tools, glibc-static clang, etc.) so UBA can intercept their I/O without going through ld.so.

To build the stub blob, just run Build.sh from wsl or a linux machine

  bash Build.sh

No toolchain needs to be installed: Build.sh uses the engine's own linux toolchain when it can find one, looking at
LINUX_MULTIARCH_ROOT, then UE_SDKS_ROOT/HostLinux/Linux_x64, then ../AutoSDK/HostLinux/Linux_x64 next to the engine root,
then ~/UnrealToolchains. It prints which toolchain it picked. If none of those exist it falls back to clang/lld/llvm on PATH
(sudo apt install --yes clang lld llvm python3, or the equivalent).

Any recent clang with lld plus objcopy/nm/readelf works. Individual tools can be pointed somewhere else with the CLANG,
CLANGXX, LD, OBJCOPY, LLVMNM and LLVMREADELF environment variables. Note that the engine toolchain ships objcopy, nm and
readelf only under their binutils names (x86_64-unknown-linux-gnu-nm etc), which Build.sh accepts.

The blob is toolchain-sensitive in one respect: it is injected into binaries built by other compilers, and the code
generation choices that matter are pinned by the flags in Build.sh (no vectorization, stack realignment, no red zone,
NDEBUG). After changing toolchain, run UbaTest plus at least one patched Go binary before checking the blob in.

Output lands at ../../../../Binaries/Linux/UnrealBuildAccelerator/UbaStaticStub.bin and is checked in to p4 alongside the other UBA Linux binaries.
