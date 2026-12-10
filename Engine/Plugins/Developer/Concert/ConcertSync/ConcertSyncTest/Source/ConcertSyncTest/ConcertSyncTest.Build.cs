// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	public class ConcertSyncTest : ModuleRules
	{
		public ConcertSyncTest(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Concert",
					"ConcertClientSharedSlate",
					"ConcertSharedSlate",
					"ConcertTransport",
					"ConcertSyncCore",
					"ConcertSyncClient",
					"ConcertSyncServer",
					"Engine"
				}
			);

			PrivateIncludePaths.AddRange(
				new string[]
				{
					Path.Combine(GetModuleDirectory("Core"), "Tests"),
				}
			);
		}
	}
}
