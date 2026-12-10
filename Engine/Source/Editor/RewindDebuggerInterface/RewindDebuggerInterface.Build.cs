// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
public class RewindDebuggerInterface : ModuleRules
{
	public RewindDebuggerInterface(ReadOnlyTargetRules Target) : base(Target)
	{

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"SlateCore",
			}
		);
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Slate",
				"ToolWidgets",
			}
		);
	}
}
