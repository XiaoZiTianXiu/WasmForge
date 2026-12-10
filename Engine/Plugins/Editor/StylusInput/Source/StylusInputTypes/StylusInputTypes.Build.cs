// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	// StylusInputTypes is header-only by contract so that consumers can reference it through
	// Public/PrivateIncludePathModuleNames (headers only, no link) and stay independent of the StylusInput plugin.
	// See README.md, "Dependencies".
	public class StylusInputTypes : ModuleRules
	{
		public StylusInputTypes(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				[
					"Core",
				]
			);
		}
	}
}
