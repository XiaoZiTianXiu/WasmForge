@echo off
setlocal

rem Copyright Epic Games, Inc. All Rights Reserved.

set LIBRARY_NAME=OpenBLAS

set BUILD_SCRIPT_NAME=%~n0%~x0
set BUILD_SCRIPT_LOCATION=%~dp0

rem Get version and architecture from arguments.
set LIBRARY_VERSION=%1
if [%LIBRARY_VERSION%]==[] goto usage

set ARCH_NAME=%2
if [%ARCH_NAME%]==[] goto usage

rem Map target arch to vcvarsall arch (host x64 cross to target).
if /I "%ARCH_NAME%"=="x64" (
    set VCVARS_ARCH=x64
) else if /I "%ARCH_NAME%"=="arm64" (
    set VCVARS_ARCH=x64_arm64
) else (
    echo Unsupported architecture: %ARCH_NAME%
    goto usage
)

rem Locate Visual Studio install via vswhere.
set VSWHERE="%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist %VSWHERE% (
    echo Could not find vswhere.exe at %VSWHERE%.
    exit /B 1
)
for /f "usebackq tokens=*" %%i in (`%VSWHERE% -latest -products * -property installationPath`) do set VS_INSTALL_PATH=%%i
if "%VS_INSTALL_PATH%"=="" (
    echo Could not locate a Visual Studio installation.
    exit /B 1
)

rem Set as VS2015 for backwards compatibility even though VS2022 is used
rem when building.
set COMPILER_VERSION_NAME=VS2015

set UE_MODULE_LOCATION=%BUILD_SCRIPT_LOCATION%

set GITHUB_REPO=https://github.com/OpenMathLib/OpenBLAS.git

set BUILD_LOCATION=%UE_MODULE_LOCATION%\Intermediate

set INSTALL_INCLUDEDIR=include

set INSTALL_LOCATION=%UE_MODULE_LOCATION%\Deploy\OpenBLAS-%LIBRARY_VERSION%
set INSTALL_INCLUDE_LOCATION=%INSTALL_LOCATION%\%INSTALL_INCLUDEDIR%
set INSTALL_WIN_ARCH_LOCATION=%INSTALL_LOCATION%\%COMPILER_VERSION_NAME%\%ARCH_NAME%

if exist %BUILD_LOCATION% (
    rmdir %BUILD_LOCATION% /S /Q)
if exist %INSTALL_INCLUDE_LOCATION% (
    rmdir %INSTALL_INCLUDE_LOCATION% /S /Q)
if exist %INSTALL_WIN_ARCH_LOCATION% (
    rmdir %INSTALL_WIN_ARCH_LOCATION% /S /Q)

mkdir %BUILD_LOCATION%
pushd %BUILD_LOCATION%

rem Download source from GitHub.
echo Cloning %LIBRARY_NAME% v%LIBRARY_VERSION%...
git clone --depth 1 --branch v%LIBRARY_VERSION% %GITHUB_REPO% OpenBLAS-%LIBRARY_VERSION%
if %errorlevel% neq 0 exit /B %errorlevel%

set SOURCE_LOCATION=%BUILD_LOCATION%\OpenBLAS-%LIBRARY_VERSION%

rem Rename DllMain to OpenBLASDllMain in memory.c to avoid LNK2005 when the
rem static library is linked into a DLL. Initialization still runs via
rem .CRT$XLB TLS callbacks. (Upstream fix: github.com/OpenMathLib/OpenBLAS/pull/5623)
pushd %SOURCE_LOCATION%
git apply --ignore-whitespace %UE_MODULE_LOCATION%\OpenBLAS_v0.3.31_RenameDllMain.patch
if %errorlevel% neq 0 exit /B %errorlevel%
popd

rem Initialize MSVC environment for the target architecture. The Ninja
rem generator picks up cl.exe, link.exe, etc. from PATH set up by vcvarsall,
rem which avoids MSBuild's toolset-version selection quirks (especially for
rem ARM64 cross-compilation, where MSBuild may silently fall back to an
rem x64-targeting cl.exe if the requested toolset version lacks ARM64 tools).
rem Pin to MSVC 14.44 so vcvarsall reliably adds the MSVC arm64 lib path to
rem %LIB%. Without this, vcvarsall silently picks a default MSVC version
rem that may lack arm64 sub-folders (e.g. 14.38.33130 on machines that have
rem older toolsets installed alongside the latest), and only the Windows
rem SDK arm64 paths end up in %LIB% — link.exe / lld-link then can't find
rem msvcrtd.lib, oldnames.lib, etc.
echo Initializing Visual Studio environment for %VCVARS_ARCH%...
call "%VS_INSTALL_PATH%\VC\Auxiliary\Build\vcvarsall.bat" %VCVARS_ARCH% -vcvars_ver=14.44
if %errorlevel% neq 0 exit /B %errorlevel%

rem Architecture-specific CMake flags.
rem
rem For ARM64:
rem   - Force CMake into cross-compile mode and select OpenBLAS's generic
rem     ARMv8 kernel. Without TARGET=ARMV8, OpenBLAS runs its host-built
rem     getarch on the x64 host (yielding x64 params) and then mis-compiles
rem     getarch_2nd with the ARM64 compiler against those params.
rem   - Use clang-cl (not MSVC cl.exe) per OpenBLAS's official Windows ARM64
rem     guidance: https://www.openmathlib.org/OpenBLAS/docs/install/
rem     OpenBLAS's ARM64 kernels include GAS-syntax inline assembly that MSVC
rem     can't parse, and the MSVC_RUNTIME_LIBRARY abstraction has no mapping
rem     for ASM-via-cl.exe in CMake 4.x (causing kernel/CMakeLists.txt to
rem     fail at generate time). clang-cl handles both correctly.
rem     clang-cl ships with VS via "C++ Clang Compiler for Windows" component
rem     and is added to PATH by vcvarsall.
if /I "%ARCH_NAME%"=="arm64" (
    set ARCH_CMAKE_FLAGS=-DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=ARM64 -DTARGET=ARMV8 -DBINARY=64 -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_ASM_COMPILER=clang-cl -DCMAKE_C_COMPILER_TARGET=aarch64-pc-windows-msvc -DCMAKE_CXX_COMPILER_TARGET=aarch64-pc-windows-msvc -DCMAKE_ASM_COMPILER_TARGET=aarch64-pc-windows-msvc -DCMAKE_LINKER_TYPE=MSVC
) else (
    set ARCH_CMAKE_FLAGS=
)

set NUM_CPU=8

rem Build OpenBLAS without OpenMP but with threading enabled.
rem Thread count is controlled at runtime via openblas_set_num_threads()
rem (set to 1 by default, raised temporarily for heavy BLAS operations).

rem ===== Debug =====
set DEBUG_BUILD_DIR=%BUILD_LOCATION%\build-debug
mkdir %DEBUG_BUILD_DIR%
pushd %DEBUG_BUILD_DIR%

echo Configuring Debug build for %LIBRARY_NAME% version %LIBRARY_VERSION%...
cmake -G Ninja %SOURCE_LOCATION%^
    %ARCH_CMAKE_FLAGS%^
    -DCMAKE_BUILD_TYPE=Debug^
    -DCMAKE_INSTALL_PREFIX="%INSTALL_LOCATION%"^
    -DBUILD_SHARED_LIBS=OFF^
    -DBUILD_WITHOUT_LAPACK=OFF^
    -DBUILD_WITHOUT_CBLAS=OFF^
    -DUSE_OPENMP=OFF^
    -DUSE_THREAD=ON^
    -DBUILD_TESTING=OFF^
    -DCMAKE_DEBUG_POSTFIX=_d^
    -DCMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP=ON
if %errorlevel% neq 0 exit /B %errorlevel%

echo Building %LIBRARY_NAME% for Debug...
cmake --build . -j%NUM_CPU%
if %errorlevel% neq 0 exit /B %errorlevel%

echo Installing %LIBRARY_NAME% for Debug...
cmake --install .
if %errorlevel% neq 0 exit /B %errorlevel%

popd

rem ===== Release =====
set RELEASE_BUILD_DIR=%BUILD_LOCATION%\build-release
mkdir %RELEASE_BUILD_DIR%
pushd %RELEASE_BUILD_DIR%

echo Configuring Release build for %LIBRARY_NAME% version %LIBRARY_VERSION%...
cmake -G Ninja %SOURCE_LOCATION%^
    %ARCH_CMAKE_FLAGS%^
    -DCMAKE_BUILD_TYPE=Release^
    -DCMAKE_INSTALL_PREFIX="%INSTALL_LOCATION%"^
    -DBUILD_SHARED_LIBS=OFF^
    -DBUILD_WITHOUT_LAPACK=OFF^
    -DBUILD_WITHOUT_CBLAS=OFF^
    -DUSE_OPENMP=OFF^
    -DUSE_THREAD=ON^
    -DBUILD_TESTING=OFF^
    -DCMAKE_DEBUG_POSTFIX=_d^
    -DCMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP=ON
if %errorlevel% neq 0 exit /B %errorlevel%

echo Building %LIBRARY_NAME% for Release...
cmake --build . -j%NUM_CPU%
if %errorlevel% neq 0 exit /B %errorlevel%

echo Installing %LIBRARY_NAME% for Release...
cmake --install .
if %errorlevel% neq 0 exit /B %errorlevel%

popd

popd

echo Moving lib directory into place...
set INSTALL_LIB_DIR=%COMPILER_VERSION_NAME%\%ARCH_NAME%
set INSTALL_LIB_LOCATION=%INSTALL_LOCATION%\%INSTALL_LIB_DIR%
mkdir %INSTALL_LIB_LOCATION%
move "%INSTALL_LOCATION%\lib" "%INSTALL_LIB_LOCATION%"

echo Done.

goto :eof

:usage
echo Build %LIBRARY_NAME% for use with Unreal Engine on Windows
echo.
echo Usage: %BUILD_SCRIPT_NAME% ^<version^> ^<architecture: x64 or arm64^>
echo.
echo Example: %BUILD_SCRIPT_NAME% 0.3.31 x64
exit /B 1

endlocal
