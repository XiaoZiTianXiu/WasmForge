// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The Wasm target platform's settings (shader formats, cook settings), modelled on
// Developer/Linux/LinuxTargetPlatformSettings.

using UnrealBuildTool;

public class WasmTargetPlatformSettings : ModuleRules
{
	public WasmTargetPlatformSettings(ReadOnlyTargetRules Target) : base(Target)
	{
		ShortName = "WasmTPSet";
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "TargetPlatform", "DesktopPlatform", "Projects" });
		// WasmPlatformProperties.h only (Core's Wasm folder joins Core's include paths for Wasm builds alone)
		PrivateIncludePaths.Add(System.IO.Path.Combine(EngineDirectory, "Platforms", "Wasm", "Source", "Runtime", "Core", "Public"));
		if (Target.bCompileAgainstEngine)
		{
			PublicIncludePathModuleNames.Add("Engine");
			PrivateDependencyModuleNames.Add("Engine");
		}
	}
}
