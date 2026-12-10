// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class ApexDestructionEditor : ModuleRules
{
	public ApexDestructionEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject", // @todo Mac: for some reason it's needed to link in debug on Mac
				"Engine",
                "ApexDestruction",
                "AssetTools",
//                "PhysX",
//                "APEX",
                "InputCore",
                "RenderCore",
                "RHI",
                "Slate",
                "SlateCore",
                "EditorStyle",
				"EditorFramework",
                "UnrealEd",
                "DesktopPlatform",
                "AssetRegistry",
                "ContentBrowser",
                "Projects",
//                "ApexDestructionLib"
            }
		);

        AddEngineThirdPartyPrivateStaticDependencies(Target,
            "FBX"
        );

        SetupModulePhysicsSupport(Target);
}
}
