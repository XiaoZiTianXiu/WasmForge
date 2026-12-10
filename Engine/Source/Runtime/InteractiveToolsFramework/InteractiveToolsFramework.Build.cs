// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class InteractiveToolsFramework : ModuleRules
{
	public InteractiveToolsFramework(ReadOnlyTargetRules Target) : base(Target)
	{
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;			
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
                "Core",
                "CoreUObject",
                "GeometryCore",
                "InputCore",
                "ApplicationCore",
				"MeshDescription"
				// ... add other public dependencies that you statically link with here ...
			}
            );			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Engine",
                "RHI",
				"RenderCore", // for gizmo components
				"Slate",
				//"SlateCore",
				// ... add private dependencies that you statically link with here ...	
			}
			);

		if (Target.bBuildEditor == true)
		{
			PrivateDependencyModuleNames.Add("EditorToolEvents");
		}
	}
}
