// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class CaptureDataEditor : ModuleRules
{
	public CaptureDataEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[]
		{
			
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"AssetDefinition",
			"UnrealEd",
			"CaptureDataCore",
			"ImgMedia",
			"PropertyEditor",
			"SlateCore",
			"Slate",
			"InputCore",
			"Engine",
			"EditorScriptingUtilities",
			"TimeManagement"
		});
	}
}
