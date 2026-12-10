// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The Wasm target platform (merges the settings and controls modules).

using UnrealBuildTool;

public class WasmTargetPlatform : ModuleRules
{
	public WasmTargetPlatform(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "TargetPlatform", "DesktopPlatform", "WasmTargetPlatformSettings", "WasmTargetPlatformControls" });
		// UWasmTargetSettings (the project settings section every web option lives in); the editor shows it under
		// Project Settings > Platforms > Wasm (Settings module, editor builds only)
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject" });
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("Settings");
		}
	}
}
