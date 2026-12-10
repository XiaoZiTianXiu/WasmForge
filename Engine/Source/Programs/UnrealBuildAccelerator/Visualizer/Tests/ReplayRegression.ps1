# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

param(
    [Parameter(Mandatory=$true)][string]$Trace,
    [Parameter(Mandatory=$true)][string]$Compiler,
    [string]$TestSource = 'ReplayRegression.cpp',
    [switch]$WithWindows,
    [string[]]$TestArguments = @()
)
$ErrorActionPreference = 'Stop'
$engine = (Resolve-Path "$PSScriptRoot/../../../../..").Path
$source = Join-Path $engine 'Source'
$intermediate = Join-Path $engine 'Intermediate/Build/Win64/x64/UbaVisualizer/Development'
# -DisableUnity uses the NU intermediate directory in UBT. Prefer its response
# files when newer, so tests exercise the binary just built, not stale unity objects.
$nonUnity = Join-Path $engine 'Intermediate/Build/Win64/x64/UbaVisualizerNU/Development'
if ((Test-Path "$nonUnity/UbaVisualizer.exe.rsp") -and
    (!(Test-Path "$intermediate/UbaVisualizer.exe.rsp") -or
     (Get-Item "$nonUnity/UbaVisualizer.exe.rsp").LastWriteTime -gt (Get-Item "$intermediate/UbaVisualizer.exe.rsp").LastWriteTime)) {
    $intermediate = $nonUnity
}
$testName = [IO.Path]::GetFileNameWithoutExtension($TestSource)
$resultDir = Join-Path $engine "Source/Programs/UnrealBuildAccelerator/Saved/Visualizer/$testName"
[void](New-Item -ItemType Directory -Force -Path $resultDir)
$object = Join-Path $resultDir 'ReplayRegression.obj'
$exe = Join-Path $resultDir 'ReplayRegression.exe'
$compileArgs = Get-Content "$intermediate/UbaVisualizer/UbaVisualizer.cpp.obj.rsp"
$compileArgs = $compileArgs | Where-Object { $_ -notmatch '^"Programs/|^/Fo|^/experimental:log|^/sourceDependencies' }
$compileArgs += '"' + (Join-Path $PSScriptRoot $TestSource) + '"'
$compileArgs += '/Fo"' + $object + '"'
$compileRsp = Join-Path $resultDir 'compile.rsp'
# Derived build response files only; production response files and binaries are untouched.
$compileArgs | Set-Content -LiteralPath $compileRsp
$linkArgs = Get-Content "$intermediate/UbaVisualizer.exe.rsp"
$linkArgs = $linkArgs | Where-Object { $_ -notmatch '^/rad|^/MANIFEST|^/SUBSYSTEM|^/OUT:|^/PDB:|^/OPT:|UbaVisualizerApp.cpp.obj' }
if (!$WithWindows) { $linkArgs = $linkArgs | Where-Object { $_ -notmatch 'UbaVisualizerWin.cpp.obj' } }
$linkArgs += @('/SUBSYSTEM:CONSOLE', '/MANIFEST:NO', '/OPT:REF', '/OPT:ICF', ('"' + $object + '"'), ('/OUT:"' + $exe + '"'), ('/PDB:"' + (Join-Path $resultDir 'ReplayRegression.pdb') + '"'))
$linkRsp = Join-Path $resultDir 'link.rsp'
$linkArgs | Set-Content -LiteralPath $linkRsp
$tracePath = (Resolve-Path $Trace).Path
Push-Location $source
try {
    & $Compiler "@$compileRsp"
    if ($LASTEXITCODE) { throw "Regression compile failed: $LASTEXITCODE" }
    & (Join-Path (Split-Path $Compiler) 'link.exe') "@$linkRsp"
    if ($LASTEXITCODE) { throw "Regression link failed: $LASTEXITCODE" }
    & $exe $tracePath @TestArguments
    if ($LASTEXITCODE) { throw "Regression failed: $LASTEXITCODE" }
}
finally { Pop-Location }
