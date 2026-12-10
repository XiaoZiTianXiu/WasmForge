// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MoverExamples : ModuleRules
{
	public MoverExamples(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"Mover",
				"EnhancedInput",
				"CableComponent",
				"GameplayTags"
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Projects"
			});
	}
}
