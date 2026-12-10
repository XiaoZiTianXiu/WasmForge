// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class SubsonicEngine : ModuleRules
{
	public SubsonicEngine(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"AudioMixerCore",
				"Core",
				"CoreUObject",
				"Engine",
				"GameplayTags",
				"SubsonicCore",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AudioExtensions",
				"AudioMixer",
				"MetasoundEngine",
				"MetasoundFrontend",
				"MetasoundGenerator",
				"MetasoundGraphCore",
				"PropertyBindingUtils",
				"SignalProcessing",
			}
		);

		bAllowUETypesInNamespaces = true;
	}
}
