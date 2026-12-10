// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class ISMPool : ModuleRules
	{
		public ISMPool(ReadOnlyTargetRules Target) : base(Target)
		{
			SetupModulePhysicsSupport(Target);

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
				}
				);

			if (Target.bBuildEditor)
			{
				PublicDependencyModuleNames.Add("UnrealEd");
			}

			bDisableAutoRTFMInstrumentation = true;
		}
	}
}
