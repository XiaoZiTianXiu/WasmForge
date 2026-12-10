// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// Reproduce from an x64 Visual Studio developer prompt in an empty scratch folder:
//   cl /nologo /MD <uba-source>\Repro\WindowsCrtStdio.c /Fe:cl.exe
//   .\cl.exe
//   <uba-bin>\UbaCli.exe -dir=<scratch>\uba local <scratch>\cl.exe
// Use absolute paths. Naming the fixture cl.exe selects UBA's MSVC application
// rules (AllowDetach() == true); do not overwrite the actual compiler.
//
// Expected: both runs print both messages; the tool exits 31. Cross-stream order
// is unspecified. UbaCli reports "Error exit code: 31" and returns its own failure
// status. Before the fix, detached UBA reports the exit code but neither message.
//
// For a controlled comparison, build UbaCli and UbaDetours before and after the
// three-file fix, using the same checkout and configuration. From the engine root:
//   Engine\Build\BatchFiles\RunUBT.bat -NoUba -NoUbaLocal -NoSNDBS -NoXGE -novfs -Target="UbaCli Win64 Development" -Target="UbaDetours Win64 Development"
// <uba-bin> is Engine\Binaries\Win64\UnrealBuildAccelerator\x64.
//
// The fix supplies inherited standard pipes through STARTUPINFO before /MD CRT
// initialization, preserves them in UbaDetours, and drains them in the host.
// Replacing missing handles after CRT initialization cannot repair cached CRT
// descriptors. This fixture deliberately does not repair handles or stream state.

#include <stdio.h>

int main(void)
{
	fprintf(stdout, "crt-stdout\n");
	fprintf(stderr, "crt-stderr\n");
	fflush(stdout);
	fflush(stderr);
	return 31;
}
