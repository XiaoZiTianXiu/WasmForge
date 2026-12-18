// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The Wasm platform's editor module. Loaded after engine init by WasmTargetPlatformControls (editor only, no
// link dependency from the target-platform module); holds the editor-side commands (Wasm.LaunchOn, Wasm.PlatformsMenu).

using UnrealBuildTool;

public class WasmPlatformEditor : ModuleRules
{
	public WasmPlatformEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "UnrealEd", "LauncherServices", "Projects", "TargetPlatform", "TargetDeviceServices", "ToolMenus", "Slate", "SlateCore", "HTTP" });
		// ITurnkeySupportModule (Wasm.PlatformsMenu)
		PrivateIncludePathModuleNames.AddRange(new string[] { "TurnkeySupport" });
	}
}
