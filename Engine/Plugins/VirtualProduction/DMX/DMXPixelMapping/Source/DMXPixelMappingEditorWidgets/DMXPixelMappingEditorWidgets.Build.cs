// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class DMXPixelMappingEditorWidgets : ModuleRules
{
	public DMXPixelMappingEditorWidgets(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange( new string[] {
			"Core",
			"CoreUObject",
			"Slate",
			"SlateCore",
		});

		PrivateDependencyModuleNames.AddRange( new string[] {
			"Core",
			"Slate",
			"SlateCore",
			
			"DMXProtocol",
			"DMXRuntime",
			"DMXPixelMappingCore",
		});
	}
}
