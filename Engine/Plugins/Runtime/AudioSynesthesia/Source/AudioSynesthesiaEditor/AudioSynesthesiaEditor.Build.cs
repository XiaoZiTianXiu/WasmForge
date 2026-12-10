// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AudioSynesthesiaEditor : ModuleRules
{
	public AudioSynesthesiaEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"AsyncFunctionResult",
				"AudioAnalyzer",
				"AudioEditor",
				"AudioExtensions",
				"AudioMixerCore",
				"AudioSynesthesia",
				"Core",
				"CoreUObject",
				"Engine",
				"EditorFramework",
				"EditorStyle",
				"EditorSubsystem",
				"InputCore",
				"Slate",
				"SlateCore",
				"UnrealEd",
            }
        );

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"AssetDefinition",
				"AssetRegistry",
				"AssetTools",
				"AudioMixer",
				"AudioSynesthesiaCore",
				"NonRealtimeAudioRenderer",
				"SignalProcessing"
			});
	}
}
