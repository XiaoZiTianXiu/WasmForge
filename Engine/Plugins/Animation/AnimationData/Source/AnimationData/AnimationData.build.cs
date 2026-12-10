// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AnimationData : ModuleRules
{
    public AnimationData(ReadOnlyTargetRules Target) : base(Target)
    {
        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "CoreUObject",
                "Engine",
                "MovieScene",
                "MovieSceneTracks",
                "Sequencer", 
                "AnimGraph",
                "ControlRig",
                "ControlRigDeveloper",
                "UnrealEd",
                "AnimationDataController",
                "AnimationCore",
                "AnimationBlueprintLibrary",
				"AnimationEditor",
				"TimeManagement"
            });

        PublicDependencyModuleNames.AddRange(
            new string[] {
                "Core",
                "AnimGraphRuntime",   
                "MovieSceneTools",
            }
        );
    }
}
