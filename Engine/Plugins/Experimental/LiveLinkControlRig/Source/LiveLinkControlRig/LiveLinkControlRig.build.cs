// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class LiveLinkControlRig : ModuleRules
	{
		public LiveLinkControlRig(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"LiveLinkInterface",
			});

			PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"InputCore",
				"Media",
				"Projects",
				"SlateCore",
				"Slate",
				"RigVM",
				"ControlRig",
			});
		}
	}
}
