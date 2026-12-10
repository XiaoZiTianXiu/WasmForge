// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

// Tiny low-tier module holding the shared UnrealConsole interface (IUnrealConsoleRuntimeModule) and the
// header-only engine prologue (UnrealConsolePrologue.h). It exists so both the Launch module (engine) and
// the UnrealConsoleRuntime plugin can share these without an engine->plugin reference (which UBT's module
// hierarchy forbids).
//
// Stays LINK-light: Core is the only link dependency. The prologue header pulls in CoreUObject/RenderCore/
// SlateCore types, but it is never compiled by this module's own .cpp — only by its two includers, which
// already link those modules. The entries below are include-path-only so this header parses standalone
// without dragging link dependencies (the Launch module references this module include-only).
public class UnrealConsoleRuntimeAPI : ModuleRules
{
	public UnrealConsoleRuntimeAPI(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.Add("Core");

		PublicIncludePathModuleNames.AddRange(new string[]
		{
			"CoreUObject",
			"RenderCore",
			"SlateCore",
		});
	}
}
