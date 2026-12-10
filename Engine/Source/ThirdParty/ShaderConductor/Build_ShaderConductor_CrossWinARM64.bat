@echo off
setlocal EnableDelayedExpansion

if not exist "ShaderConductor" goto IncorrectWorkingDir


echo 
echo ************************************
echo *** Make sure to run the regular Win64 script first, WinARM64 requires some executables to run on the host platform.
echo ************************************


set CONFIG=RelWithDebInfo
REM Run build script with "-debug" argument to get debuggable shader conductor
if "%1"=="-debug" set CONFIG=Debug

REM The version of Visual Studio tools to use for compilation, this must match what is used by CIS build machines.  
REM (just search your email for MSVC, version bumps are always broadcasted)
REM NOTE: Different versions can be installed through the Visual Studio Installer in the "individual component" view by filtering for MSVC.
REM NOTE: Be sure to also install the corresponding ATL package for x64 AMD ARM64.
set VS_VERSION_STRING=";VisualStudioVersion=17.8"

set ENGINE_THIRD_PARTY_BIN=..\..\Binaries\ThirdParty\ShaderConductor\WinArm64
set ENGINE_THIRD_PARTY_SOURCE=..\..\Source\ThirdParty\ShaderConductor

set VSPROJ_SHADERCONDUCTOR_LIB=ALL_BUILD.vcxproj
set VSPROJ_DXCOMPILER_APP=External\DirectXShaderCompiler\tools\clang\tools\dxc\dxc.vcxproj

if not exist "..\%ENGINE_THIRD_PARTY_BIN%" goto IncorrectWorkingDir
where python >nul 2>nul || goto PythonNotFound

if exist ShaderConductor\lib\WinArm64 goto Continue
echo 
echo ************************************
echo *** Creating ShaderConductor\lib\WinArm64...
mkdir ShaderConductor\lib
mkdir ShaderConductor\lib\WinArm64

:Continue
echo 
echo ************************************
echo *** Checking out files...
pushd ..\%ENGINE_THIRD_PARTY_BIN%
	p4 edit ./...
popd

pushd ShaderConductor\lib\WinArm64
	p4 edit ./...
popd

mkdir ..\..\..\Intermediate\ShaderConductorWinARM64
pushd ..\..\..\Intermediate\ShaderConductorWinARM64


	set CLANG_TABLEGEN=%CD%\..\ShaderConductor\External\DirectXShaderCompiler\RelWithDebInfo\bin\clang-tblgen.exe
	set LLVM_TABLEGEN=%CD%\..\ShaderConductor\External\DirectXShaderCompiler\RelWithDebInfo\bin\llvm-tblgen.exe
	
	echo 
	echo ************************************
	echo *** CMake
	echo *** Using clang-tblgen.exe from Win build: %CLANG_TABLEGEN%
	echo *** Using llvm-tblgen.exe from Win build: %LLVM_TABLEGEN%
	cmake -G "Visual Studio 17 2022" -A arm64 -DCLANG_TABLEGEN="%CLANG_TABLEGEN%" -DLLVM_TABLEGEN="%LLVM_TABLEGEN%" %ENGINE_THIRD_PARTY_SOURCE%\ShaderConductor || goto :BuildFailed

	echo 
	echo ************************************
	echo *** MSBuild
	
	MSbuild.exe "%VSPROJ_SHADERCONDUCTOR_LIB%" -nologo -v:m -maxCpuCount -p:Platform=arm64;Configuration="%CONFIG%%VS_VERSION_STRING%" || goto :BuildFailed
	MSbuild.exe "%VSPROJ_DXCOMPILER_APP%" -nologo -v:m -maxCpuCount -p:Platform=arm64;Configuration="%CONFIG%%VS_VERSION_STRING%" || goto :BuildFailed

	
	
	REM Binaries from a failed or debug build must not keep the version of the binaries that they replace.
	del /f /q %ENGINE_THIRD_PARTY_BIN%\ShaderConductorVersion.txt 2>nul
	if exist %ENGINE_THIRD_PARTY_BIN%\ShaderConductorVersion.txt goto :BuildFailed

	echo 
	echo ************************************
	echo *** Copying to final destination
 	xcopy External\DirectXShaderCompiler\%CONFIG%\bin\dxc.pdb			%ENGINE_THIRD_PARTY_BIN%\dxc.pdb  /F /Y || goto :BuildFailed
 	xcopy External\DirectXShaderCompiler\%CONFIG%\bin\dxc.exe			%ENGINE_THIRD_PARTY_BIN%\dxc.exe  /F /Y || goto :BuildFailed
 	xcopy External\DirectXShaderCompiler\%CONFIG%\bin\dxcompiler.pdb	%ENGINE_THIRD_PARTY_BIN%\dxcompiler.pdb  /F /Y || goto :BuildFailed
 	xcopy Bin\%CONFIG%\dxcompiler.dll									%ENGINE_THIRD_PARTY_BIN%\dxcompiler.dll  /F /Y || goto :BuildFailed
 	xcopy Bin\%CONFIG%\ShaderConductor.dll								%ENGINE_THIRD_PARTY_BIN%\ShaderConductor.dll  /F /Y || goto :BuildFailed
 	xcopy Bin\%CONFIG%\ShaderConductor.pdb								%ENGINE_THIRD_PARTY_BIN%\ShaderConductor.pdb  /F /Y || goto :BuildFailed
	xcopy Lib\%CONFIG%\ShaderConductor.lib								%ENGINE_THIRD_PARTY_SOURCE%\ShaderConductor\lib\WinArm64  /F /Y || goto :BuildFailed
	xcopy Bin\%CONFIG%\ShaderConductorCmd.pdb							%ENGINE_THIRD_PARTY_BIN%\ShaderConductorCmd.pdb  /F /Y || goto :BuildFailed
	xcopy Bin\%CONFIG%\ShaderConductorCmd.exe							%ENGINE_THIRD_PARTY_BIN%\ShaderConductorCmd.exe  /F /Y || goto :BuildFailed

	REM Only release binaries are versioned by their source, so that shaders compiled by debug binaries are not cached
	REM under the version of release binaries.
	if not "%CONFIG%"=="Debug" (
		echo
		echo ************************************
		echo *** Writing the version of the binaries
		python %ENGINE_THIRD_PARTY_SOURCE%\WriteShaderConductorVersion.py %ENGINE_THIRD_PARTY_BIN% || goto :BuildFailed
		REM p4 edit above opens the version only if it is already in source control.
		p4 add %ENGINE_THIRD_PARTY_BIN%\ShaderConductorVersion.txt
	)
popd

goto :EOF

:BuildFailed
popd
echo ERROR: Failed to build ShaderConductor. The version of the binaries was not written.
exit /b 1

:PythonNotFound
echo ERROR: python must be on PATH to write the version of the binaries.
exit /b 1

:IncorrectWorkingDir
echo ERROR: This script must be run from the Engine\Source\ThirdParty\ShaderConductor directory.
