// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class MediaCompositing : ModuleRules
	{
		public MediaCompositing(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"Engine",
					"MediaUtils",
					"MovieScene",
					"MovieSceneTracks",
					"TimeManagement",
				});

			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.Add("UnrealEd");
			}

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"AsyncFunctionResult",
					"Media",
					"MediaAssets",
					"RenderCore",
					"RHI",
				});
		}
	}
}
