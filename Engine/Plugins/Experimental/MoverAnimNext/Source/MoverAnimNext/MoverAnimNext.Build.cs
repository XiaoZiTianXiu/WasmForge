// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MoverAnimNext : ModuleRules
{
	public MoverAnimNext(ReadOnlyTargetRules Target) : base(Target)
	{
		bAllowUETypesInNamespaces = true;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"Mover",
				"UAF",
				"UAFAnimNode",
				"PoseSearch"
			}
			);
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"RigVM",
				"Engine",
				"Chaos",
				"PhysicsCore",
				"DeveloperSettings",
				"AnimationCore",
				"ChaosMover",
				"GameplayTags",
				"UAFAnimGraph"
			}
			);

		if (Target.bBuildEditor == true)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"RigVMDeveloper"
				}
			);
		}

		SetupGameplayDebuggerSupport(Target);
	}
}
