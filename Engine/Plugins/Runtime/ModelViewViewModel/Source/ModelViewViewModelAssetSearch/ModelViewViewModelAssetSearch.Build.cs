// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using System.Collections.Generic;
using UnrealBuildTool;

public class ModelViewViewModelAssetSearch : ModuleRules 
{
	public ModelViewViewModelAssetSearch(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetSearch",
				"Core",
				"CoreUObject",
				"ModelViewViewModel",
				"ModelViewViewModelBlueprint",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"InputCore",
				"UMGEditor",
			});
	}
}
