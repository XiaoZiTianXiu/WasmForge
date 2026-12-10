// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class MetasoundEngineTest : ModuleRules
	{
		public MetasoundEngineTest(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDefinitions.AddRange(
				new string[]
				{
					"METASOUND_PLUGIN=Metasound",
					"METASOUND_MODULE=MetasoundEngineTest"
				}
			);

			PrivateDependencyModuleNames.AddRange
			(
				new string[]
				{
					"Core",
					"CoreUObject",
					"CQTest",
					"Engine",
					"AudioExtensions",
					"AudioChannelAgnosticCore",
					"AudioMixer",
					"NonRealtimeAudioRenderer",
					"SignalProcessing",
					"Projects",
					"AutomationDriver",
					"InputCore",
					"Slate",
					"SlateCore"
				}
			);

			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.AddRange
				(
					new string[]
					{
						"MetasoundEditor",
						"PropertyEditor",
						"UnrealEd"
					}
				);
			}

			PublicDependencyModuleNames.AddRange
			(
				new string[]
				{
					"MetasoundGraphCore",
					"MetasoundGenerator",
					"MetasoundFrontend",
					"MetasoundEngine",
					"MetasoundStandardNodes"
				}
			);
		}
	}
}
