// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class AudioPlatformConfiguration : ModuleRules
	{
		public AudioPlatformConfiguration(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject"
				}
			);

			PublicIncludePathModuleNames.AddRange(
				new string[]
				{
					"CoreUObject"
				}
			);

			PrivateIncludePathModuleNames.Add("Engine");

			AddEngineThirdPartyPrivateStaticDependencies(Target, "UELibSampleRate");
			PrivateDefinitions.Add("WITH_LIBSAMPLERATE=1");
		}
	}
}
