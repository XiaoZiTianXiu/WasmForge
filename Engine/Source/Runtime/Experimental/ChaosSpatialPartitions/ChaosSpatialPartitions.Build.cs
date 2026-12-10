// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Linq;
using System.Collections.Generic;

namespace UnrealBuildTool.Rules
{
	public class ChaosSpatialPartitions : ModuleRules
	{
		public ChaosSpatialPartitions(ReadOnlyTargetRules Target) : base(Target)
		{
			BinariesSubFolder = "NoRedist";

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"ChaosCore",
				}
			);

			// Add the tests directory to our private include paths so we can include common test objects.
			PrivateIncludePaths.Add(TestsDirectory);
			bForceIncludeTestsFolder = true; // Tests folder is reserved for Low Level Tests, include it here

			PublicDefinitions.Add("COMPILE_WITHOUT_UNREAL_SUPPORT=0");
			PrivateDefinitions.Add("CHAOS_INCLUDE_LEVEL_1=1");

			if (Target.bUseChaosMemoryTracking == true)
			{
				PublicDefinitions.Add("CHAOS_MEMORY_TRACKING=1");
			}
			else
			{
				PublicDefinitions.Add("CHAOS_MEMORY_TRACKING=0");
			}

			CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;
		}
	}
}
