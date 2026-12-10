// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class InputBlueprintNodes : ModuleRules
	{
        public InputBlueprintNodes(ReadOnlyTargetRules Target) : base(Target)
        {
	        PublicDependencyModuleNames.AddRange(new string[] { "InputEditor", });
	        
            PrivateDependencyModuleNames.AddRange(
				new string[] {
					"AssetTools",
					"BlueprintEditorLibrary",
					"BlueprintGraph",
                    "Core",
					"CoreUObject",
                    "Engine",
					"EnhancedInput",
					"GraphEditor",
                    "InputCore",
					"KismetCompiler",
					"PropertyEditor",
                    "Slate",
                    "SlateCore",
                    "UnrealEd",
                    "UMGEditor",
                    "UMG",
                    "DataValidation"
                }
            );
        }
    }
}