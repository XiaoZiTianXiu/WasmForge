// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace UnrealBuildTool.Rules
{
	[SupportedPlatforms("Win64", "Mac", "Linux")]
	public class DatasmithExporterUI : ModuleRules
	{
		public DatasmithExporterUI(ReadOnlyTargetRules Target)
			: base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"DatasmithCore",
					"DatasmithExporter",
					"DesktopPlatform",
					"DirectLink",
					"InputCore",
					"Slate",
					"SlateCore",
				});
		}
	}
}