// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class InterchangeNodes : ModuleRules
	{
		public InterchangeNodes(ReadOnlyTargetRules Target) : base(Target)
		{
			// This module does not depend on the Engine module. This is intentional.
			// The InterchangeWorker program does not compile against the Engine module
			// but depends on this module.
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"InterchangeCore",
				}
			);
		}
	}
}
