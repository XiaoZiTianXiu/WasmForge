// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class AbilitySystemGameFeatureActions : ModuleRules
	{
        public AbilitySystemGameFeatureActions(ReadOnlyTargetRules Target) : base(Target)
		{
			ShortName = "AbilitySysGFAs";

			PublicDependencyModuleNames.AddRange(
				new string[]
                {
                    "Core",
                    "CoreUObject",
					"DeveloperSettings",
					"Engine",
                    "ModularGameplay",
					"DataRegistry"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"GameFeatures",
					"GameplayAbilities",
				}
			);
		}
	}
}
