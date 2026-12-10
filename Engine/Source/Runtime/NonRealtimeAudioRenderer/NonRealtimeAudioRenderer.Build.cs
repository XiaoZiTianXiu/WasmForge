// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class NonRealtimeAudioRenderer : ModuleRules
	{
		public NonRealtimeAudioRenderer(ReadOnlyTargetRules Target) : base(Target)
		{
            PrivateIncludePathModuleNames.Add("TargetPlatform");

            PublicIncludePathModuleNames.Add("AudioMixer");

            PrivateDependencyModuleNames.AddRange(
            new string[] {
                    "Core",
                    "CoreUObject",
                    "Engine",
                    "AudioMixerCore",
                    "SignalProcessing",
                    "AudioMixer",
                }
			);

            AddEngineThirdPartyPrivateStaticDependencies(Target,
					"UEOgg",
					"Vorbis",
					"VorbisFile",
					"libOpus",
					"UELibSampleRate"
					);
        }
	}
}
