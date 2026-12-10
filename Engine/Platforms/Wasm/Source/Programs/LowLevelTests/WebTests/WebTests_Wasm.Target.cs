// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class WebTestsTarget_Wasm : WebTestsTarget
{
	public WebTestsTarget_Wasm(TargetInfo Target) : base(Target)
	{
		// The test runner runs in Node or a page through the global Module, and exits when main returns (as WasmRuntimeTest)
		WasmPlatform.bNodeSmoke = true;
		// Catch2 reports a failed REQUIRE with an exception; the objects are compiled with -fexceptions (bForceEnableExceptions),
		// and em++ needs it at link too, or a throw aborts the program
		WasmPlatform.ExtraLinkArgs = "-fexceptions";
	}
}
