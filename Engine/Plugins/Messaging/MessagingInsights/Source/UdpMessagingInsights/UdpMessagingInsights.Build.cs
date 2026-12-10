// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class UdpMessagingInsights : ModuleRules
	{
		public UdpMessagingInsights(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"ApplicationCore",
				"Core",
				"CoreUObject",
				"Messaging",
				"Networking",
				"Slate",
				"SlateCore",
				"TraceAnalysis",
				"TraceLog",
				"TraceInsights",
				"TraceInsightsCore",
				"TraceServices",
				"UdpMessaging",
			});

			if (Target.bCompileAgainstEngine)
			{
				PrivateDependencyModuleNames.AddRange(new string[]
				{
					"Engine",
				});
			}
		}
	}
}
