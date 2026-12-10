// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MetaHumanCaptureData : ModuleRules
{
	public MetaHumanCaptureData(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CaptureDataCore",
			"ImgMedia"
		});

		if (Target.Type == TargetType.Editor)
		{
			// TODO: This is required for the capture data to create a UFootageComponent
			// ideally the UFootageComponent would be able to be created in a runtime environment
			// but it currently depends on editor only functions from CustomMaterialUtils
			PrivateDependencyModuleNames.Add("MetaHumanImageViewer");
			PrivateDependencyModuleNames.Add("DirectoryWatcher");
		}
	}
}