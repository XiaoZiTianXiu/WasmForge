// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class MassDeveloper : ModuleRules
	{
		public static bool IsMassTraceAnalysisEnabled(ReadOnlyTargetRules Target)
		{
			return Target.Platform.IsInGroup(UnrealPlatformGroup.Desktop)
				&& (Target.Type == TargetType.Editor || Target.Type == TargetType.Program);
		}

		public MassDeveloper(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
			});

			if (IsMassTraceAnalysisEnabled(Target))
			{
				PublicDependencyModuleNames.Add("TraceServices");

				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"TraceLog",
						"TraceAnalysis",
					});

				PublicDefinitions.Add("UE_MASS_TRACE_ANALYSIS_ENABLED=1");
			}
			else
			{
				PublicDefinitions.Add("UE_MASS_TRACE_ANALYSIS_ENABLED=0");
			}
		}
	}
}
