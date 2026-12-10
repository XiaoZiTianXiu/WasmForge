// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class RigVMDeveloper : ModuleRules
{
    public RigVMDeveloper(ReadOnlyTargetRules Target) : base(Target)
    {
	    CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;

        PublicDependencyModuleNames.AddRange(
            new string[] {
                "Core",
                "CoreUObject",
                "Engine",
                "RigVM",
                "VisualGraphUtils",
                "KismetCompiler",
                "Projects",
                "Json",
                "Scribble",
                "AssetTools",
                "AnimationCore"
            }
        );

        if (Target.bBuildEditor == true)
        {
            PrivateDependencyModuleNames.AddRange(
                new string[]
                {
					"EditorFramework",
                    "UnrealEd",
					"Slate",
					"SlateCore",
					"MessageLog",
					"BlueprintGraph",
					"GraphEditor",
					"ApplicationCore",
                }
			);

            bool bAddBlueprintEditorDependency = true;
            PublicDefinitions.Add("WITH_RIGVMLEGACYEDITOR=" + (bAddBlueprintEditorDependency ? '1' : '0'));
            if (bAddBlueprintEditorDependency)
            {
	            PrivateDependencyModuleNames.Add("Kismet");
            }
            
            PrivateIncludePathModuleNames.Add("RigVMEditor");
            DynamicallyLoadedModuleNames.Add("RigVMEditor");

            // RigVM.uplugin enables PythonScriptPlugin for editor targets, and PythonScriptPlugin compiles with or without Python
            PrivateDependencyModuleNames.Add("PythonScriptPlugin");
            // Python3 defines WITH_PYTHON, which PyGenUtilAccessor.h tests. An include path module adds its public definitions as well as its include paths.
            // PythonScriptPlugin depends on Python3 privately, so it doesn't pass WITH_PYTHON on
            PrivateIncludePathModuleNames.Add("Python3");
        }
        else
        {
            PrivateDefinitions.Add("WITH_PYTHON=0");
        }
        PrivateIncludePaths.Add(Path.Combine(EngineDirectory,"Source/ThirdParty/inja/inja-3.5.0/single_include"));
        PrivateIncludePaths.Add(Path.Combine(EngineDirectory,"Source/ThirdParty/inja/inja-3.5.0/third_party/include"));
    }
}
