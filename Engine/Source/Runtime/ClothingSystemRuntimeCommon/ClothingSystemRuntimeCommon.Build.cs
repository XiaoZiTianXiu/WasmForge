// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ClothingSystemRuntimeCommon : ModuleRules
{
	public ClothingSystemRuntimeCommon(ReadOnlyTargetRules Target) : base(Target)
	{
		SetupModulePhysicsSupport(Target);

		PublicIncludePathModuleNames.Add("ClothingSystemRuntimeInterface");

		PublicDependencyModuleNames.AddRange(
		new string[] {
			"Core",
			"CoreUObject",
			"ClothingSystemRuntimeInterface"
		}
		);

		PrivateDependencyModuleNames.AddRange(
		new string[]
		{
			"Engine",
			"Slate"
		}
		);
	}
}
