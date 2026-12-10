// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class DirectLinkTest : ModuleRules
	{
		public DirectLinkTest(ReadOnlyTargetRules Target) : base(Target)
		{
			// #ue_directlink_cleanup move to QAEnterprise
			PublicDependencyModuleNames.AddRange(new string[]{
				"Core",
				"DatasmithCore",
				"DatasmithTranslator",
				"DirectLink",
			});

			PrivateDependencyModuleNames.AddRange(new string[]{
				"CoreUObject",
				"Engine",
			});
		}
	}
}
