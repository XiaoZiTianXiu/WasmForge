// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TechAudioToolsMetaSoundEditor : ModuleRules
{
    public TechAudioToolsMetaSoundEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
	            "Blutility",
                "Core",
				"MetasoundEditor",
				"MetasoundEngine",
				"MetasoundFrontend",
				"ModelViewViewModel",
				"ModelViewViewModelEditor",
				"TechAudioTools",
				"TechAudioToolsMetaSound",
				"UnrealEd",
            }
        );

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "CoreUObject",
                "Engine",
            }
        );
    }
}
