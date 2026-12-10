<#
.SYNOPSIS
  Rebuild the Wasm kit's Dawn pieces: webgpu_dawn.dll/.lib and ue_tint.lib for Win64, libue_tint.a for Linux, and the emdawnwebgpu
  package for the web, from Dawn chromium/8059 (42d0e90fe355) with the Tint patches in Build/ThirdPartySource/dawn-tint-*.patch.
  Every machine path is a parameter.

.DESCRIPTION
  Stages (each is one call; Configure and ConfigureWasm fetch Dawn's third-party dependencies over the network, so they need
  the network):
    Patch          git am the Tint patches onto a clean chromium/8059 checkout in -DawnRoot
    Configure      CMake/Ninja configure of the native build (out/win-rel): D3D12 only, monolithic shared library, Tint cmd
    PatchDeps      git am the dependency patches (Build/ThirdPartySource/dawn-spirv-tools-*.patch) inside the fetched
                   third_party/spirv-tools/src. After every Configure: its dependency fetch checks each dependency out at
                   its DEPS revision, which undoes them (Build refuses a checkout without them); then configures again without the
                   fetch, so the version stamp names the patched SPIRV-Tools tree and no later CMake run fetches again
    Build          build webgpu_dawn (and the HelloTriangle sample); -Targets names others (ue_tint_harness_static,
                   tint_cmd_tint_cmd for PGO training)
    PgoMerge       merge an instrumented build's .profraw files (-ProfRaw) into -Pgo, and record -DawnRoot beside it
    ConfigureWasm  emcmake configure of the wasm build (out/wasm) with -Emsdk
    BuildWasm      build the emdawnwebgpu package
    ConfigureLinux UE 5.9: Linux x86_64 cross configure (out/linux-rel) of the in-process shader translator with UE's Linux
                   toolchain from AutoSDK (-LinuxRoot): fetches the dependencies, applies the dependency patches, writes the
                   CMake toolchain file into the build folder, configures without the fetch
    BuildLinux     UE 5.9: build out/linux-rel/src/tint/libue_tint.a (dawn-tint-0025: one prelinked object)
    StageLinux     UE 5.9: copy libue_tint.a to Source/ThirdParty/Tint/chromium-8059/lib/Linux/x86_64/Release
    Stage          copy the outputs into Engine/Platforms/Wasm (lib/Win64, Build/ThirdParty/emdawnwebgpu) (rebuilt binaries
                   will not be byte-identical to the tracked ones: check behaviour with the WGSL sweep)
                   Both print no sha1s: they name the kit files that changed and the Build/CheckKit.py --write command that
                   refreshes kit-manifest.sha1 and KIT.md under KIT.md's line-ending rule (and how to add a new file's row)
  The compiler is MSVC from -MsvcRoot (AutoSDK 14.50.35739 by default; 14.51 is banned for this branch) with the Windows SDK
  from -WinSdkRoot; no vcvars is needed. CMake and Ninja come from -CMake and -Ninja (not installed on the build machine as of
  2026-10-31).

  UE 5.9: ue_tint.lib, the in-process shader translator ShaderFormatWGSL links on Win64 (dawn-tint-0022's C API, ue_tint.h,
  as one static library: dawn-tint-0023), is built with clang-cl (-Compiler clang-cl: AutoSDK LLVM 20.1.8 from -LlvmBin, with
  the MSVC headers and libraries of -MsvcRoot), full LTO and the checked-in profile (-Pgo, below), and prelinked (-Prelink):
  every Tint, SPIRV-Tools and abseil object is merged into one object in which only the UETint_* functions are external.
  Build it with the oldest MSVC UE 5.9 accepts (14.44, -MsvcRoot): objects compiled against a newer one's headers reference
  __std_* helpers an older one's runtime libraries lack. Pass the same switches to every stage, and Configure into a fresh
  out/win-rel (CMake keeps its first configure's flags; Configure refuses a build folder configured with other ones).
  From a clean chromium/8059 checkout at T:\dawn-8059 (the root tint.profdata.root names; subst a drive letter onto the
  checkout's parent), with L = -Compiler clang-cl -Pgo Build/ThirdPartySource/tint-pgo/Win64/tint.profdata -UeLibrary
  -Prelink -MsvcRoot <MSVC 14.44>:
    -Stage Patch; -Stage Configure L; -Stage PatchDeps L; -Stage Build L -Targets ue_tint_harness_static; -Stage Stage L
  Stage with -UeLibrary copies ue_tint.lib to Source/ThirdParty/Tint/chromium-8059/lib/Win64/x64/Release and ue_tint.h to
  Source/ThirdParty/Tint/chromium-8059/include. ue_tint_harness_static (the gate harness against ue_tint.lib) runs the
  library-vs-executable gate (src/tint/ue/harness.cc).
  The profile is Build/ThirdPartySource/tint-pgo/Win64/tint.profdata. clang-cl names a function in an anonymous namespace after
  its source file's absolute path, so the profile only matches builds from the checkout path it was trained in;
  tint.profdata.root records that path and -Pgo refuses another -DawnRoot. Build fails when more than -PgoMaxOutOfDate
  translation units warn that the profile is out of date. Retrain after any change to the patches, Dawn or LLVM:
    -Compiler clang-cl -PgoGenerate through Configure, PatchDeps and Build -Targets tint_cmd_tint_cmd; run that tint.exe
    --server over a full shader dump (both tiers' arguments, IR validation asserts on and off) with
    LLVM_PROFILE_FILE=<folder>\%p.profraw, closing its stdin at the end so it writes the profile; then
    -Stage PgoMerge -ProfRaw <folder> -Pgo <tint.profdata>

  libue_tint.a for Linux x86_64 (the same C API, linked by ShaderFormatWGSL on Linux), cross-compiled on Win64 with the
  Linux toolchain UE 5.9 uses (AutoSDK v26_clang-20.1.8-rockylinux8, -LinuxRoot, by default LINUX_MULTIARCH_ROOT) and UE's
  compile flags for Linux modules (the toolchain's libc++, -fPIC, hidden visibility, -mssse3, -fno-math-errno), full LTO,
  no profile (it would have to be trained on Linux), from the same patched checkout (after -Stage Patch, T:\dawn-8059):
    -Stage ConfigureLinux; -Stage BuildLinux; -Stage StageLinux

  UE 5.9: no Tint executable is staged; the shader format runs only the in-process ue_tint. dawn-tint-0020 (mimalloc behind
  the tint command's operator new/delete) only acts when the TINT_MIMALLOC_DIR environment variable is set at configure time;
  this script clears it, so ue_tint.lib links no mimalloc.
  Both compilers get prefix maps (MSVC /d1trimfile, clang -ffile-prefix-map): no machine path in the binaries' __FILE__.

  Status: run for UE 5.9 (Win64 host): ue_tint.lib as staged.

.EXAMPLE
  powershell -File Engine/Platforms/Wasm/Build/BuildDawn.ps1 -Stage Patch -DawnRoot <Dawn checkout>
#>
param(
    [ValidateSet('Patch', 'Configure', 'PatchDeps', 'Build', 'PgoMerge', 'ConfigureWasm', 'BuildWasm', 'ConfigureLinux', 'BuildLinux', 'StageLinux', 'Stage')][string]$Stage = 'Build',
    [Parameter(Mandatory = $true)][string]$DawnRoot,
    [string]$Emsdk = $env:WASM_EMSDK_ROOT,
    [string]$MsvcRoot = $(if ($env:UE_SDKS_ROOT) { Join-Path $env:UE_SDKS_ROOT 'HostWin64\Win64\VS2026\14.50.35739' } else { '' }),
    [string]$WinSdkRoot = $(if ($env:UE_SDKS_ROOT) { Join-Path $env:UE_SDKS_ROOT 'HostWin64\Win64\Windows Kits\10' } else { '' }),
    [string]$WinSdkVersion = '10.0.26100.0',
    [string]$CMake = 'cmake',
    [string]$Ninja = 'ninja',
    [int]$Jobs = 24,
    [string[]]$Targets = @('webgpu_dawn', 'HelloTriangle'),
    [string]$DawnBase = '42d0e90fe355',
    # UE 5.9: the SPIRV-Tools revision chromium/8059's DEPS pins; PatchDeps applies the dawn-spirv-tools patches onto it
    [string]$SpirvToolsBase = 'd6f63db7031c',
    # UE 5.9: the native compiler; clang-cl is AutoSDK LLVM 20.1.8 with the MSVC headers and libraries of -MsvcRoot
    [ValidateSet('cl', 'clang-cl')][string]$Compiler = 'cl',
    [string]$LlvmBin = $(if ($env:UE_SDKS_ROOT) { Join-Path $env:UE_SDKS_ROOT 'HostWin64\Win64\LLVM\20.1.8\bin' } else { '' }),
    # UE 5.9 (clang-cl): -Pgo <profdata> builds with ThinLTO and that profile (its .root file must name -DawnRoot), or is
    # PgoMerge's output; -PgoGenerate builds the instrumented Tint that trains it; -ProfRaw is PgoMerge's input folder
    [string]$Pgo = '',
    [switch]$PgoGenerate,
    [string]$ProfRaw = '',
    [int]$PgoMaxOutOfDate = 4,
    # UE 5.9: also build ue_tint (dawn-tint-0022: the in-process shader translator's C API, ue_tint.h; dawn-tint-0023: as
    # one static library, -Targets ue_tint_static, out/win-rel/src/tint/static/ue_tint.lib); Stage stages the library
    [switch]$UeLibrary,
    # UE 5.9 (clang-cl, with -UeLibrary): ue_tint.lib as one LTO-prelinked object (dawn-tint-0023's UETINT_PRELINK): full
    # LTO instead of ThinLTO, so every object is bitcode; only UETint_* stays external
    [switch]$Prelink,
    # UE 5.9: the Linux cross toolchain (AutoSDK HostWin64/Linux_x64/v26_clang-20.1.8-rockylinux8) for the Linux stages
    [string]$LinuxRoot = $(if ($env:LINUX_MULTIARCH_ROOT) { $env:LINUX_MULTIARCH_ROOT } elseif ($env:UE_SDKS_ROOT) { Join-Path $env:UE_SDKS_ROOT 'HostWin64\Linux_x64\v26_clang-20.1.8-rockylinux8' } else { '' })
)
$ErrorActionPreference = 'Stop'
# UE 5.9: Engine/Platforms/Wasm, and the wasm build folder (one variable held both, so Stage wrote into the build folder)
$Wasm = Split-Path -Parent $PSScriptRoot
$Native = Join-Path $DawnRoot 'out\win-rel'
$WasmOut = Join-Path $DawnRoot 'out\wasm'
$LinuxOut = Join-Path $DawnRoot 'out\linux-rel'

function Set-MsvcEnv {
    if (-not $MsvcRoot -or -not (Test-Path $MsvcRoot)) { throw "MSVC not found at '$MsvcRoot' (pass -MsvcRoot or set UE_SDKS_ROOT)" }
    if ($MsvcRoot -match '14\.51') { throw "MSVC 14.51 is banned for this branch: $MsvcRoot" }
    $inc = Join-Path $WinSdkRoot "Include\$WinSdkVersion"
    $lib = Join-Path $WinSdkRoot "Lib\$WinSdkVersion"
    $env:INCLUDE = @((Join-Path $MsvcRoot 'include'), (Join-Path $MsvcRoot 'atlmfc\include'), "$inc\ucrt", "$inc\um", "$inc\shared", "$inc\winrt") -join ';'
    $env:LIB = @((Join-Path $MsvcRoot 'lib\x64'), (Join-Path $MsvcRoot 'atlmfc\lib\x64'), "$lib\ucrt\x64", "$lib\um\x64") -join ';'
    $env:PATH = @((Join-Path $MsvcRoot 'bin\Hostx64\x64'), (Join-Path $WinSdkRoot "bin\$WinSdkVersion\x64"), $env:PATH) -join ';'
    if ($Compiler -eq 'clang-cl') {
        if (-not $LlvmBin -or -not (Test-Path (Join-Path $LlvmBin 'clang-cl.exe'))) { throw "clang-cl not found in '$LlvmBin' (pass -LlvmBin or set UE_SDKS_ROOT)" }
        $env:PATH = "$LlvmBin;$env:PATH"
    }
}

# UE 5.9: the native compiler's CMake settings
function Get-CompilerArgs {
    if ($Compiler -eq 'cl') { return @('-DCMAKE_C_COMPILER=cl', '-DCMAKE_CXX_COMPILER=cl') }
    $b = $LlvmBin.TrimEnd('\')
    return @("-DCMAKE_C_COMPILER=$b\clang-cl.exe", "-DCMAKE_CXX_COMPILER=$b\clang-cl.exe", "-DCMAKE_LINKER=$b\lld-link.exe",
        "-DCMAKE_AR=$b\llvm-lib.exe",
        # CMake cannot scan dawncpp_module (C++20 modules) under clang-cl; Tint does not use it
        '-DDAWN_SUPPORTS_CXX_MODULES=OFF')
}

# UE 5.9: the profile's checkout root (tint.profdata.root): clang-cl's anonymous-namespace names hash the absolute source path
function Assert-PgoRoot {
    $file = "$Pgo.root"
    if (-not (Test-Path $file)) { throw "$file is missing: it names the checkout path $Pgo was trained in" }
    $want = (Get-Content $file -Raw).Trim().TrimEnd('\')
    $have = (Resolve-Path $DawnRoot).Path.TrimEnd('\')
    if ($want -ne $have) { throw "$Pgo was trained in $want, not ${have}: build from that path (subst a drive letter) or retrain" }
}

# UE 5.9: ThinLTO, or full LTO for -Prelink (its prelink merges the bitcode objects into one module)
function Get-LtoFlag { if ($Prelink) { return '-flto' } return '-flto=thin' }

# UE 5.9: extra compile and link flags for -Pgo and -PgoGenerate (clang-cl only)
function Get-PgoFlags {
    if ($Compiler -ne 'clang-cl') {
        if ($Pgo -or $PgoGenerate) { throw '-Pgo and -PgoGenerate need -Compiler clang-cl' }
        return @('', '')
    }
    if ($Pgo -and $PgoGenerate) { throw 'pass -Pgo or -PgoGenerate, not both' }
    if ($PgoGenerate) {
        $rt = Join-Path $LlvmBin '..\lib\clang\20\lib\windows\clang_rt.profile-x86_64.lib'
        if (-not (Test-Path $rt)) { throw "the profile runtime $rt is missing" }
        return @(" $(Get-LtoFlag) -fprofile-instr-generate", " $((Resolve-Path $rt).Path)")
    }
    if ($Pgo) {
        Assert-PgoRoot
        $p = (Resolve-Path $Pgo).Path
        if ($p -match ' ') { throw "the profile path cannot hold a space: $p" }
        # Out-of-date profile data stays a warning (SPIRV-Tools builds with -Werror) and Build counts it
        return @(" $(Get-LtoFlag) -fprofile-instr-use=$p -Wno-profile-instr-unprofiled -Wno-error=profile-instr-out-of-date", '')
    }
    return @('', '')
}

function Set-EmsdkEnv {
    if (-not $Emsdk -or -not (Test-Path (Join-Path $Emsdk '.emscripten'))) { throw "emsdk not found at '$Emsdk' (pass -Emsdk or set WASM_EMSDK_ROOT)" }
    $env:EMSDK = $Emsdk
    $env:EM_CONFIG = Join-Path $Emsdk '.emscripten'
    $node = (Get-ChildItem (Join-Path $Emsdk 'node') -Directory | Select-Object -First 1).FullName
    $py = (Get-ChildItem (Join-Path $Emsdk 'python') -Directory | Select-Object -First 1).FullName
    $env:PATH = @((Join-Path $Emsdk 'upstream\emscripten'), (Join-Path $Emsdk 'upstream\bin'), "$node\bin", $node, $py, $env:PATH) -join ';'
}

# UE 5.9: MSVC trims the checkout's root from __FILE__ (/d1trimfile, a prefix with its trailing separator)
function Get-TrimFlag {
    $root = (Resolve-Path $DawnRoot).Path.TrimEnd('\', '/') + '\'
    if ($Compiler -eq 'clang-cl') { return "/clang:-ffile-prefix-map=$root=" }
    return "/d1trimfile:$root"
}

# UE 5.9: clang (emscripten) maps the checkout and the emsdk to fixed names, both slash forms
function Get-PrefixMapFlags {
    $maps = @()
    foreach ($pair in @(@((Resolve-Path $DawnRoot).Path, 'dawn'), @($Emsdk, '/emsdk'))) {
        $native = $pair[0].TrimEnd('\', '/')
        foreach ($from in @($native, $native.Replace('\', '/')) | Select-Object -Unique) { $maps += "-ffile-prefix-map=$from=$($pair[1])" }
    }
    return $maps -join ' '
}

function Invoke-Checked([string]$Exe, [string[]]$ArgList) {
    & $Exe @ArgList
    if ($LASTEXITCODE -ne 0) { throw "failed ($LASTEXITCODE): $Exe $($ArgList -join ' ')" }
}

# UE 5.9: the sha1 of every file under the staged folders, so Write-KitRefresh can name the ones staging changed
function Get-StagedHashes([string[]]$Paths) {
    $h = @{}
    foreach ($p in $Paths) {
        if (Test-Path $p) { Get-ChildItem $p -File -Recurse | Where-Object { $_.Name -ne '.gitignore' } | ForEach-Object { $h[$_.FullName] = (Get-FileHash $_.FullName -Algorithm SHA1).Hash } }
    }
    return $h
}

# The engine's Python for Win64, at the version Source/ThirdParty/Python3/PythonVersions.txt selects (DEFAULT_Win64, else DEFAULT;
# a DIR_ of '.' is the unversioned folder). Never build a Python3 path by hand: CheckPythonVersions.py fails a consumer that does.
function Get-EnginePython([string]$EngineDir) {
    $values = @{}
    Get-Content (Join-Path $EngineDir 'Source\ThirdParty\Python3\PythonVersions.txt') | ForEach-Object { if ($_ -match '^\s*([^#=\s][^=]*)=(.*)$') { $values[$Matches[1].Trim()] = $Matches[2].Trim() } }
    $version = if ($values['DEFAULT_Win64']) { $values['DEFAULT_Win64'] } else { $values['DEFAULT'] }
    $root = Join-Path $EngineDir 'Binaries\ThirdParty\Python3'
    if ($values["DIR_$version"] -and $values["DIR_$version"] -ne '.') { $root = Join-Path $root $values["DIR_$version"] }
    return Join-Path (Join-Path $root 'Win64') 'python.exe'
}

# UE 5.9: kit-manifest.sha1 and KIT.md are written by Build/CheckKit.py, which applies their line-ending rule (text rows hash
# the LF form), not by this script (Get-FileHash hashes raw bytes, so a CRLF text file got a wrong '*' row)
function Write-KitRefresh([hashtable]$Before, [string[]]$Paths) {
    $after = Get-StagedHashes $Paths
    $changed = @($after.Keys | Where-Object { $Before[$_] -ne $after[$_] } | ForEach-Object { $_.Substring($Wasm.Length + 1).Replace('\', '/') } | Sort-Object)
    if (-not $changed) { Write-Host 'kit files unchanged: kit-manifest.sha1 and KIT.md need no refresh'; return }
    $listed = @(Get-Content (Join-Path $Wasm 'kit-manifest.sha1') | ForEach-Object { if ($_ -match '^[0-9a-fA-F]{40} [ *](.+)$') { $Matches[1] } })
    $new = @($changed | Where-Object { $_ -notin $listed })
    $py = Get-EnginePython (Split-Path -Parent (Split-Path -Parent $Wasm))
    $check = Join-Path $Wasm 'Build\CheckKit.py'
    $line = "kit files changed: $($changed -join ', '); refresh kit-manifest.sha1 and KIT.md: $py $check --write (Mac/Linux: python3 Engine/Platforms/Wasm/Build/CheckKit.py --write)"
    if ($new) { $line += "; not in the manifest: $($new -join ', ') (to track one, add --add <path> --text for a p4 text file, --binary otherwise, to that command)" }
    Write-Host $line
}

# UE 5.9: the SPIRV-Tools patches, and a check that the fetched checkout carries them ($SpirvToolsBase plus exactly those commits)
function Get-SpirvToolsPatches {
    return @(Get-ChildItem (Join-Path $PSScriptRoot 'ThirdPartySource') -Filter 'dawn-spirv-tools-*.patch' | Sort-Object Name)
}

function Assert-SpirvToolsPatched([string]$When) {
    $patches = Get-SpirvToolsPatches
    if ($patches.Count -eq 0) { return }
    $src = Join-Path $DawnRoot 'third_party\spirv-tools\src'
    $count = & git -C $src rev-list --count "$SpirvToolsBase..HEAD"
    if ($LASTEXITCODE -ne 0 -or [int]$count -ne $patches.Count) {
        throw "SPIRV-Tools in $src does not carry the $($patches.Count) dawn-spirv-tools patch(es) $When; run -Stage PatchDeps after Configure (Configure's dependency fetch undoes them)"
    }
}

switch ($Stage) {
    'Patch' {
        $head = (& git -C $DawnRoot rev-parse HEAD).Trim()
        if (-not $head.StartsWith($DawnBase)) { throw "Dawn checkout $DawnRoot is at $head, expected $DawnBase (chromium/8059)" }
        $patches = Get-ChildItem (Join-Path $PSScriptRoot 'ThirdPartySource') -Filter 'dawn-tint-*.patch' | Sort-Object Name
        Invoke-Checked 'git' (@('-C', $DawnRoot, 'am') + ($patches | ForEach-Object { $_.FullName }))
    }
    'Configure' {
        Set-MsvcEnv
        $pgoFlags = Get-PgoFlags
        # UE 5.9: /Zc:inline, as UE compiles: no unreferenced inline functions and template instantiations in the objects
        # (the same code: gate 0 mismatches; an MSVC librarian-merged ue_tint.lib is 120 MB instead of 370 MB)
        $cFlags = (Get-TrimFlag) + ' /Zc:inline' + $pgoFlags[0]
        $linkFlags = '/STACK:8388608' + $pgoFlags[1]
        # UE 5.9: lld-link stamps the link time into the PE header unless /Brepro (then a hash of the output): same bytes
        # from the same sources, profile and root
        if ($Compiler -eq 'clang-cl') { $linkFlags += ' /Brepro' }
        # UE 5.9: CMake keeps a build folder's first flags, so a folder configured with other ones is refused
        # dawn-tint-0020 links mimalloc into the tint executable when TINT_MIMALLOC_DIR is set at configure time: not here
        Remove-Item Env:TINT_MIMALLOC_DIR -ErrorAction SilentlyContinue
        $extra = @()
        if ($UeLibrary) { $extra += '-DTINT_UE_LIBRARY=ON' }
        if ($Prelink) {
            if ($Compiler -ne 'clang-cl' -or -not $UeLibrary) { throw '-Prelink needs -Compiler clang-cl and -UeLibrary' }
            if (-not $Pgo -and -not $PgoGenerate) { $cFlags += ' -flto' }
            $extra += '-DUETINT_PRELINK=ON'
        }
        $stamp = Join-Path $Native 'ue-flags.txt'
        $flags = "$Compiler|$cFlags|$linkFlags|$($extra -join ' ')"
        if ((Test-Path $stamp) -and (Get-Content $stamp -Raw).Trim() -ne $flags) { throw "$Native was configured with other flags: delete it and configure again" }
        Invoke-Checked $CMake (@('-S', $DawnRoot, '-B', $Native, '-G', 'Ninja', "-DCMAKE_MAKE_PROGRAM=$Ninja", '-DCMAKE_BUILD_TYPE=Release') + (Get-CompilerArgs) + @(
            '-DDAWN_FETCH_DEPENDENCIES=ON',
            '-DDAWN_BUILD_MONOLITHIC_LIBRARY=SHARED', '-DDAWN_ENABLE_D3D12=ON', '-DDAWN_ENABLE_VULKAN=OFF', '-DDAWN_ENABLE_D3D11=OFF',
            '-DDAWN_ENABLE_OPENGLES=OFF', '-DDAWN_ENABLE_DESKTOP_GL=OFF', '-DTINT_BUILD_SPV_READER=ON', '-DTINT_BUILD_WGSL_WRITER=ON',
            '-DTINT_BUILD_CMD_TOOLS=ON', '-DDAWN_BUILD_SAMPLES=ON', '-DTINT_BUILD_TESTS=OFF', '-DDAWN_BUILD_TESTS=OFF',
            '-DDAWN_BUILD_PROTOBUF=OFF',
            # UE 5.9: __FILE__ relative to the checkout. Tint's ICE messages quote it and ShaderFormatWGSL cooks them into
            # stub shaders (the release scan found absolute Dawn/Tint source paths in shader libraries). _INIT keeps CMake's
            # own MSVC defaults
            "-DCMAKE_C_FLAGS_INIT=$cFlags", "-DCMAKE_CXX_FLAGS_INIT=$cFlags",
            # UE 5.9: an 8 MB stack reserve. Tint recurses per nesting level, and MSVC's frames overflow the default 1 MB on
            # deeply nested shaders (RenderSkyAtmosphereEditorHudPS/0: 418 selection merges, 0xC00000FD)
            "-DCMAKE_EXE_LINKER_FLAGS_INIT=$linkFlags") + $extra)
        Set-Content -Path $stamp -Value $flags -Encoding ascii
    }
    'PatchDeps' {
        # UE 5.9: after Configure, whose dependency fetch (tools/fetch_dawn_dependencies.py) checks every dependency out at
        # its DEPS revision and so undoes these
        $src = Join-Path $DawnRoot 'third_party\spirv-tools\src'
        $head = (& git -C $src rev-parse HEAD).Trim()
        if (-not $head.StartsWith($SpirvToolsBase)) { throw "SPIRV-Tools checkout $src is at $head, expected $SpirvToolsBase (run Configure first)" }
        $patches = Get-SpirvToolsPatches
        if ($patches.Count -gt 0) { Invoke-Checked 'git' (@('-C', $src, 'am') + ($patches | ForEach-Object { $_.FullName })) }
        # UE 5.9: configure again, now without the dependency fetch: CMake takes the SPIRV-Tools tree hash for ue_tint's
        # version stamp at configure time (so it names the patched tree), and no CMake re-run inside a build fetches again
        if (Test-Path (Join-Path $Native 'CMakeCache.txt')) {
            Set-MsvcEnv
            Invoke-Checked $CMake @('-S', $DawnRoot, '-B', $Native, '-DDAWN_FETCH_DEPENDENCIES=OFF')
        }
    }
    'Build' {
        Set-MsvcEnv
        Assert-SpirvToolsPatched 'before the build'
        if ($Pgo) { Assert-PgoRoot }
        # UE 5.9: clang takes __DATE__ and __TIME__ from SOURCE_DATE_EPOCH, here the commit time of chromium/8059 itself (not
        # HEAD: git am stamps the patches with the time they were applied), so the same sources give the same bytes
        if ($Compiler -eq 'clang-cl') { $env:SOURCE_DATE_EPOCH = (& git -C $DawnRoot log -1 --format=%ct $DawnBase).Trim() }
        # A CMake re-run inside the build reads TINT_MIMALLOC_DIR again (dawn-tint-0020): keep it unset, as Configure did
        Remove-Item Env:TINT_MIMALLOC_DIR -ErrorAction SilentlyContinue
        $stale = 0
        & $CMake (@('--build', $Native, '-j', "$Jobs", '--target') + $Targets) | ForEach-Object {
            if ($_ -match 'profile data may be out of date') { ++$stale }
            $_
        }
        if ($LASTEXITCODE -ne 0) { throw "failed ($LASTEXITCODE): $CMake --build $Native" }
        if ($Pgo) {
            Write-Host "profile out-of-date warnings: $stale translation units (limit $PgoMaxOutOfDate)"
            if ($stale -gt $PgoMaxOutOfDate) { throw "$Pgo is out of date for $stale translation units: retrain it (.DESCRIPTION)" }
        }
        # A CMake re-run inside the build (a CMake file changed) fetches the dependencies again
        Assert-SpirvToolsPatched 'after the build (CMake re-ran and fetched the dependencies: run PatchDeps, then Build again)'
    }
    'PgoMerge' {
        # UE 5.9: the profile, and the checkout root it was trained in (see Assert-PgoRoot)
        if (-not $Pgo -or -not $ProfRaw) { throw 'PgoMerge needs -Pgo <out profdata> and -ProfRaw <folder of .profraw files>' }
        $raw = @(Get-ChildItem $ProfRaw -Filter '*.profraw' | Sort-Object Name | ForEach-Object { $_.FullName })
        if ($raw.Count -eq 0) { throw "no .profraw files in $ProfRaw" }
        Invoke-Checked (Join-Path $LlvmBin 'llvm-profdata.exe') (@('merge', '-o', $Pgo) + $raw)
        Set-Content -Path "$Pgo.root" -Value (Resolve-Path $DawnRoot).Path.TrimEnd('\') -Encoding ascii
    }
    'ConfigureLinux' {
        $sys = Join-Path $LinuxRoot 'x86_64-unknown-linux-gnu'
        if (-not $LinuxRoot -or -not (Test-Path (Join-Path $sys 'bin\clang++.exe'))) { throw "Linux toolchain not found at '$LinuxRoot' (pass -LinuxRoot or set LINUX_MULTIARCH_ROOT)" }
        # Dawn's own dependency fetch (what DAWN_FETCH_DEPENDENCIES runs), then the dependency patches on top
        Invoke-Checked 'python' @((Join-Path $DawnRoot 'tools\fetch_dawn_dependencies.py'), '--directory', $DawnRoot)
        $src = Join-Path $DawnRoot 'third_party\spirv-tools\src'
        $patches = Get-SpirvToolsPatches
        $count = [int](& git -C $src rev-list --count "$SpirvToolsBase..HEAD")
        if ($count -eq 0 -and $patches.Count -gt 0) { Invoke-Checked 'git' (@('-C', $src, 'am') + ($patches | ForEach-Object { $_.FullName })) }
        Assert-SpirvToolsPatched 'before the Linux configure'
        # The toolchain file, written here so the kit holds no machine path: UE's Linux module flags (LinuxToolChain.cs),
        # full LTO (dawn-tint-0025's prelink merges bitcode), and prefix maps that make __FILE__ relative to the checkout
        $r = $sys.Replace('\', '/')
        $root = (Resolve-Path $DawnRoot).Path.TrimEnd('\', '/')
        $maps = "-ffile-prefix-map=$($root.Replace('\', '/'))/= -ffile-prefix-map=$($root.Replace('\', '\\'))\\="
        New-Item -ItemType Directory -Force $LinuxOut | Out-Null
        $toolchain = Join-Path $LinuxOut 'toolchain-linux-x64.cmake'
        Set-Content -Path $toolchain -Encoding ascii -Value @(
            'set(CMAKE_SYSTEM_NAME Linux)', 'set(CMAKE_SYSTEM_PROCESSOR x86_64)',
            "set(UE_LINUX_ROOT `"$r`")", 'set(CMAKE_SYSROOT "${UE_LINUX_ROOT}")',
            'set(CMAKE_C_COMPILER "${UE_LINUX_ROOT}/bin/clang.exe")', 'set(CMAKE_CXX_COMPILER "${UE_LINUX_ROOT}/bin/clang++.exe")',
            'set(CMAKE_C_COMPILER_TARGET x86_64-unknown-linux-gnu)', 'set(CMAKE_CXX_COMPILER_TARGET x86_64-unknown-linux-gnu)',
            'set(CMAKE_AR "${UE_LINUX_ROOT}/bin/llvm-ar.exe" CACHE FILEPATH "")', 'set(CMAKE_RANLIB "${UE_LINUX_ROOT}/bin/llvm-ranlib.exe" CACHE FILEPATH "")',
            'set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)', 'set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)', 'set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)',
            "set(UE_FLAGS `"-fPIC -fvisibility=hidden -fvisibility-inlines-hidden -mssse3 -fno-math-errno -flto $maps`")",
            'set(CMAKE_C_FLAGS_INIT "${UE_FLAGS}")', 'set(CMAKE_CXX_FLAGS_INIT "${UE_FLAGS} -nostdinc++ -isystem ${UE_LINUX_ROOT}/include/c++/v1")',
            'set(UE_LINK "-fuse-ld=lld -nostdlib++")',
            'set(CMAKE_CXX_STANDARD_LIBRARIES "${UE_LINUX_ROOT}/lib64/libc++.a ${UE_LINUX_ROOT}/lib64/libc++abi.a -lpthread -lm" CACHE STRING "")',
            'set(CMAKE_EXE_LINKER_FLAGS_INIT "${UE_LINK}")', 'set(CMAKE_SHARED_LINKER_FLAGS_INIT "${UE_LINK}")')
        Remove-Item Env:TINT_MIMALLOC_DIR -ErrorAction SilentlyContinue
        Invoke-Checked $CMake @('-S', $DawnRoot, '-B', $LinuxOut, '-G', 'Ninja', "-DCMAKE_MAKE_PROGRAM=$Ninja", '-DCMAKE_BUILD_TYPE=Release',
            "-DCMAKE_TOOLCHAIN_FILE=$($toolchain.Replace('\', '/'))", '-DDAWN_FETCH_DEPENDENCIES=OFF', '-DDAWN_BUILD_PROTOBUF=OFF',
            '-DDAWN_ENABLE_VULKAN=OFF', '-DDAWN_ENABLE_OPENGLES=OFF', '-DDAWN_ENABLE_DESKTOP_GL=OFF', '-DDAWN_ENABLE_NULL=ON',
            '-DDAWN_USE_X11=OFF', '-DDAWN_USE_WAYLAND=OFF', '-DDAWN_USE_GLFW=OFF', '-DTINT_BUILD_SPV_READER=ON', '-DTINT_BUILD_WGSL_WRITER=ON',
            '-DTINT_BUILD_CMD_TOOLS=ON', '-DDAWN_BUILD_SAMPLES=OFF', '-DTINT_BUILD_TESTS=OFF', '-DDAWN_BUILD_TESTS=OFF', '-DTINT_UE_LIBRARY=ON')
    }
    'BuildLinux' {
        Assert-SpirvToolsPatched 'before the Linux build'
        $env:SOURCE_DATE_EPOCH = (& git -C $DawnRoot log -1 --format=%ct $DawnBase).Trim()
        Remove-Item Env:TINT_MIMALLOC_DIR -ErrorAction SilentlyContinue
        Invoke-Checked $CMake @('--build', $LinuxOut, '-j', "$Jobs", '--target', 'ue_tint_static')
    }
    'StageLinux' {
        $dst = Join-Path $Wasm 'Source\ThirdParty\Tint\chromium-8059\lib\Linux\x86_64\Release\libue_tint.a'
        $before = Get-StagedHashes @($dst)
        New-Item -ItemType Directory -Force (Split-Path $dst) | Out-Null
        Copy-Item (Join-Path $LinuxOut 'src\tint\libue_tint.a') $dst -Force
        Write-KitRefresh $before @($dst)
    }
    'ConfigureWasm' {
        Set-EmsdkEnv
        Invoke-Checked 'emcmake.bat' @($CMake, '-S', $DawnRoot, '-B', $WasmOut, '-G', 'Ninja', "-DCMAKE_MAKE_PROGRAM=$Ninja",
            '-DCMAKE_BUILD_TYPE=Release', '-DDAWN_FETCH_DEPENDENCIES=ON', '-DDAWN_BUILD_PROTOBUF=OFF', '-DTINT_BUILD_TESTS=OFF',
            '-DDAWN_BUILD_TESTS=OFF',
            # UE 5.9: no machine paths (Release already defines NDEBUG)
            "-DCMAKE_C_FLAGS_INIT=$(Get-PrefixMapFlags)", "-DCMAKE_CXX_FLAGS_INIT=$(Get-PrefixMapFlags)")
    }
    'BuildWasm' {
        Set-EmsdkEnv
        # chromium/8059: the package copies the C++ module interface before anything generates it, so build that first
        Invoke-Checked $CMake @('--build', $WasmOut, '-j', "$Jobs", '--target', 'dawncpp_module')
        Invoke-Checked $CMake @('--build', $WasmOut, '-j', "$Jobs", '--target', 'emdawnwebgpu_pkg')
    }
    'Stage' {
        if ($UeLibrary) {
            # UE 5.9: the in-process shader translator: the static library and its C API header, nothing else
            $kit = Join-Path $Wasm 'Source\ThirdParty\Tint\chromium-8059'
            $files = @(
                @((Join-Path $Native 'src\tint\static\ue_tint.lib'), (Join-Path $kit 'lib\Win64\x64\Release\ue_tint.lib')),
                @((Join-Path $DawnRoot 'src\tint\ue\ue_tint.h'), (Join-Path $kit 'include\ue_tint.h')))
            $before = Get-StagedHashes @($files | ForEach-Object { $_[1] })
            foreach ($f in $files) {
                New-Item -ItemType Directory -Force (Split-Path $f[1]) | Out-Null
                Copy-Item $f[0] $f[1] -Force
            }
            Write-KitRefresh $before @($files | ForEach-Object { $_[1] })
            break
        }
        $lib = Join-Path $Wasm 'Source\ThirdParty\WebGPU\lib\Win64'
        $dst = Join-Path $Wasm 'Build\ThirdParty\emdawnwebgpu'
        $before = Get-StagedHashes @($lib, $dst)
        foreach ($f in @('webgpu_dawn.dll', 'webgpu_dawn.lib')) {
            Copy-Item (Join-Path $Native $f) (Join-Path $lib $f) -Force
        }
        $pkg = Join-Path $WasmOut 'emdawnwebgpu_pkg'
        if (Test-Path $pkg) {
            # UE 5.9: the kit's emdawnwebgpu.port.py carries a UE change (it links the kit archive); keep it, then
            # rebuild that archive from the new webgpu.cpp: python Build/BuildThirdParty.py emdawnwebgpu
            $port = Join-Path $dst 'emdawnwebgpu.port.py'
            $kept = if (Test-Path $port) { [System.IO.File]::ReadAllBytes($port) } else { $null }
            Copy-Item (Join-Path $pkg '*') $dst -Recurse -Force
            if ($kept) {
                [System.IO.File]::WriteAllBytes($port, $kept)
                Write-Host "kept the kit's emdawnwebgpu.port.py; merge the package's by hand if it changed, then run BuildThirdParty.py emdawnwebgpu"
            }
        }
        Write-KitRefresh $before @($lib, $dst)
    }
}
