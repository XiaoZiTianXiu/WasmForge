// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
public class KismetCompiler : ModuleRules
{
	public KismetCompiler(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"FieldNotification",
				"InputCore",
				"EditorFramework",
				"UnrealEd",
				"MovieScene",
				//"MovieSceneTools",
				"BlueprintGraph",
				"AnimGraph",
				"MessageLog",
				"Kismet",
				"ScriptDisassembler",
			}
			);
	}
}
