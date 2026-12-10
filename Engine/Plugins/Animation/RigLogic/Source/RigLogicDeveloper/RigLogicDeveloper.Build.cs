// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class RigLogicDeveloper : ModuleRules
	{
		public RigLogicDeveloper(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"MessageLog",
					"RigLogicModule"
				}
			);

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"AnimationCore",
				}
			);

			if (Target.bBuildEditor == true)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"AnimGraph",
						"BlueprintGraph",
					}
				);

				PrivateIncludePathModuleNames.Add("RigLogicEditor");
				DynamicallyLoadedModuleNames.Add("RigLogicEditor");
			}
		}
	}
}
