// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using UnrealBuildTool.Rules;

public class AudioCQTests : ModuleRules
{
	public AudioCQTests(ReadOnlyTargetRules Target)
		: base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(
			new string[] {
					"AudioExtensions",
					"AudioLinkEngine",
					"AudioMixer",
					"Core",
					"CoreUObject",
					"CQTest",
					"Engine",
					"SignalProcessing",
					"SoundFieldRendering",
				 }
			);
	}
}
