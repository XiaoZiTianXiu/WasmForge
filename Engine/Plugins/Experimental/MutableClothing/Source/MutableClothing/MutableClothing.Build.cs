// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MutableClothing : ModuleRules
{
	public MutableClothing(ReadOnlyTargetRules TargetRules) : base(TargetRules)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"ClothingSystemRuntimeCommon",
			});
		
        PublicDependencyModuleNames.AddRange(
	        new string[]
	        {
		        "CustomizableObject",
     		});
    }
}
