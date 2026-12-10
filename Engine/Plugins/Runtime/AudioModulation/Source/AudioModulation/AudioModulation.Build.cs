// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class AudioModulation : ModuleRules
	{
		// Set this to false & disable MetaSound plugin dependency
		// by setting MetaSound's field '"Enabled": false' in the
		// AudioModulation.uplugin if running Modulation without
		// MetaSound support.
		public static bool bIncludeMetaSoundSupport = true;

		public AudioModulation(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"AudioExtensions",
					"AudioMixer",
					"Core",
					"LevelSequence",
					"MovieScene",
					"MovieSceneTracks",
					"WaveTable"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AudioMixer",
					"AudioMixerCore",
					"CoreUObject",
					"DeveloperSettings",
					"Engine",
					"Projects",
					"SignalProcessing",
					"TraceLog"
				}
			);

			if (bIncludeMetaSoundSupport)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"MetasoundEngine",
						"MetasoundFrontend",
						"MetasoundGraphCore"
					}
				);
			}

			if (Target.Type == TargetType.Editor)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"Slate",
						"SlateCore"
					}
				);
			}

			PublicDefinitions.Add("WITH_AUDIOMODULATION=1");
			if (bIncludeMetaSoundSupport)
			{
				PublicDefinitions.Add("WITH_AUDIOMODULATION_METASOUND_SUPPORT=1");
			}
			else
			{
				PublicDefinitions.Add("WITH_AUDIOMODULATION_METASOUND_SUPPORT=0");
			}

			PrivateDefinitions.AddRange(
				new string[]
				{
					"METASOUND_PLUGIN=AudioModulation",
					"METASOUND_MODULE=AudioModulation"
				});
		}
	}
}
