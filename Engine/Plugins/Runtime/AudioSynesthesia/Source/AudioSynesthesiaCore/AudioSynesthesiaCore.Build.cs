// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class AudioSynesthesiaCore : ModuleRules
	{
        public AudioSynesthesiaCore(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicIncludePathModuleNames.AddRange(
				new string[] {
					"AudioAnalyzer"
				}
			);
			
            PublicDependencyModuleNames.AddRange(
				new string[] {
                    "Core",
					"CoreUObject",
					"SignalProcessing",
                }
            );

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"AudioMixerCore"
				}
			);
		}
	}
}
