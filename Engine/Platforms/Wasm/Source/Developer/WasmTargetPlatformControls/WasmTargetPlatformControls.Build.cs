// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The Wasm target platform's controls (texture formats; no devices: UAT and the
// harness serve and run the build), modelled on Developer/Linux/LinuxTargetPlatformControls.

using UnrealBuildTool;

public class WasmTargetPlatformControls : ModuleRules
{
	public WasmTargetPlatformControls(ReadOnlyTargetRules Target) : base(Target)
	{
		ShortName = "WasmTPCon";
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "TargetPlatform", "DesktopPlatform", "Projects", "WasmTargetPlatformSettings" });
		// WasmPlatformProperties.h only (Core's Wasm folder joins Core's include paths for Wasm builds alone)
		PrivateIncludePaths.Add(System.IO.Path.Combine(EngineDirectory, "Platforms", "Wasm", "Source", "Runtime", "Core", "Public"));
		if (Target.bCompileAgainstEngine)
		{
			PublicIncludePathModuleNames.Add("Engine");
			PrivateDependencyModuleNames.Add("Engine");
			PrivateIncludePathModuleNames.Add("TextureCompressor");
		}
		// The editor commands (Wasm.LaunchOn) live in WasmPlatformEditor, loaded after engine init in the editor;
		// built here without a link dependency, so the target-platform module never pulls UnrealEd in early
		if (Target.Type == TargetType.Editor)
		{
			DynamicallyLoadedModuleNames.Add("WasmPlatformEditor");
		}
	}
}
