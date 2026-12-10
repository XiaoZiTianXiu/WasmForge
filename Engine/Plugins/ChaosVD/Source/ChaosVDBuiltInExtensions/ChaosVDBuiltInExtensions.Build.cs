// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ChaosVDBuiltInExtensions : ModuleRules
{
    public ChaosVDBuiltInExtensions(ReadOnlyTargetRules Target) : base(Target)
    {
	    PublicDependencyModuleNames.AddRange(
		    new string[]
		    {
			    "ChaosVD",
		    });

	    PrivateDependencyModuleNames.AddRange(
            new string[]
            {
	            "Core",
                "CoreUObject",
                "Engine",
                "ChaosVDData",
                "ChaosVDRuntime",
                "Slate",
                "SlateCore",
                "ToolMenus",
                "UnrealEd",
                "EditorWidgets",
                "TraceServices",
				"InputCore",
				"TypedElementFramework",
				"AppFramework",
	}
        );
        
        SetupModulePhysicsSupport(Target);
    }
}