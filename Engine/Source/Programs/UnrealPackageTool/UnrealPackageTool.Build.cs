// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class UnrealPackageTool : ModuleRules
{
	public UnrealPackageTool(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicIncludePathModuleNames.Add("Launch");
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ApplicationCore", // AssetRegistry requires this 
				"Core",
				"CoreUObject",
				"Projects",
				"SQLiteCore",
				"AssetRegistry",
				"CookMetadata"
			}
		);

		bUseUnity = false;
		PrivateDependencyModuleNames.Add("CLI11");
		
		bEnableExceptions = true;
		bTreatAsEngineModule = true; // So we can use internal headers
	}
}
