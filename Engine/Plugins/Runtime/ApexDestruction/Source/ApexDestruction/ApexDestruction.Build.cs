// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class ApexDestruction : ModuleRules
{
	public ApexDestruction(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject", // @todo Mac: for some reason it's needed to link in debug on Mac
				"Engine",
//				"PhysX",
//				"APEX",
				"RHI",
				"RenderCore",
//				"ApexDestructionLib",
				"NavigationSystem",
            }
		);

        if (Target.Type == TargetType.Editor)
        {
            PrivateDependencyModuleNames.AddRange(
                new string[] {
					"EditorFramework",
                    "UnrealEd"
                }
            );
        }
        
        SetupModulePhysicsSupport(Target);
	}
}
