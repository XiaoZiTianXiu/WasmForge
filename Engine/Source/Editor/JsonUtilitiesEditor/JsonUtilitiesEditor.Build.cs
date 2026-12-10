// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class JsonUtilitiesEditor : ModuleRules
{
    public JsonUtilitiesEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PrivateDependencyModuleNames.AddRange(
	        new string[]
	        {
		        "Core",
		        "CoreUObject",
		        "Engine",
		        "UnrealEd",
		        "Slate",
		        "SlateCore",
		        "Json",
		        "JsonUtilities",
		        "BlueprintGraph",
		        "AssetTools",
	        }
        );
       
        PrivateIncludePaths.Add(
	        System.IO.Path.Combine(GetModuleDirectory("JsonUtilities"), "Private")
	    );
    }
}