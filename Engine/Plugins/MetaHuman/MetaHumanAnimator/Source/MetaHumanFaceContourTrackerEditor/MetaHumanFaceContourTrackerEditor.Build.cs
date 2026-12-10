// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class MetaHumanFaceContourTrackerEditor : ModuleRules
{
	public MetaHumanFaceContourTrackerEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[] {
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"UnrealEd",
			"AssetDefinition",
			"MetaHumanCoreEditor",
			"MetaHumanFaceContourTracker",
			"MetaHumanCore",
		});
	}
}