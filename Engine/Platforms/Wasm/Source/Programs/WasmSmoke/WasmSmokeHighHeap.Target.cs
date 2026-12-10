// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// WasmSmoke with every address above 2 GB: static data, the stacks and the heap start at 2 GB (-sGLOBAL_BASE=2gb), so a
// lowered Memory64 glue that indexes the heap with a signed shift fails at once. Runs in Node; WasmSmokeMain.cpp adds the
// high-heap checks under WASMSMOKE_HIGH_HEAP. Win64 builds it as plain WasmSmoke (those checks are Wasm only), as it builds
// WasmSmoke, so tools that build every target of a changed module for the host can.

using UnrealBuildTool;

[SupportedPlatforms("Wasm", "Win64")]
public class WasmSmokeHighHeapTarget : TargetRules
{
	public WasmSmokeHighHeapTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Program;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		LinkType = TargetLinkType.Monolithic;
		LaunchModuleName = "WasmSmoke";

		bBuildDeveloperTools = false;
		bBuildWithEditorOnlyData = false;
		bCompileAgainstEngine = false;
		bCompileAgainstCoreUObject = true;
		bCompileAgainstApplicationCore = false;
		bCompileICU = false;
		bIsBuildingConsoleApplication = true;

		WasmPlatform.bNodeSmoke = true;
		// The checks are written for this link: wasm64 lowered to 32-bit memory (-sMEMORY64=2) with a 4 GB maximum heap. Set
		// here, after UnrealBuildTool applies its command line, so -NoWasmLowerMemory64 or -WasmMaximumMemoryMB= cannot change it
		WasmPlatform.bLowerMemory64 = true;
		WasmPlatform.MaximumMemoryMB = 4096;
		// static data at 2 GB, the heap and the stacks after it; the initial heap holds both
		WasmPlatform.InitialMemoryMB = 2304;
		WasmPlatform.ExtraLinkArgs = "-sGLOBAL_BASE=2gb";
		GlobalDefinitions.Add("WASMSMOKE_HIGH_HEAP=1");
	}
}
