// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class RemoteControlMultiUser : ModuleRules
	{
		public RemoteControlMultiUser(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
			new string[]
			{
			});

			PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ConcertSyncClient", // Dependancy to register our transaction filters. Needs to enable that plugin. Would be better to have modular feature interface functionality
				"Core",
				"CoreUObject",
				"RemoteControl",
			});
		}
	}
}
