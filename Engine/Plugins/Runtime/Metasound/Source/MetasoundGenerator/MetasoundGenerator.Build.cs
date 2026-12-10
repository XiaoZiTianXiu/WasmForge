// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class MetasoundGenerator : ModuleRules
	{
        public MetasoundGenerator(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"SignalProcessing",
					"Engine",
					"AudioExtensions",
					"TraceLog",
					"AudioChannelAgnosticCore"
				}
			);

            PublicDependencyModuleNames.AddRange(
				new string[] {
                    "Core",
					"CoreUObject",
					"AudioMixer",
					"MetasoundGraphCore",
					"MetasoundStandardNodes",
					"MetasoundFrontend"
                }
            );
		}
	}
}
