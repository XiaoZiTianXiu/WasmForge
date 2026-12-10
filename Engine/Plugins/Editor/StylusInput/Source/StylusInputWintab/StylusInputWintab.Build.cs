// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class StylusInputWintab : ModuleRules
	{
		public StylusInputWintab(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				[
					"Core",
					"ApplicationCore",
					"Slate",
					"SlateCore",
					"StylusInput",
					"Wintab"
				]
			);
		}
	}
}