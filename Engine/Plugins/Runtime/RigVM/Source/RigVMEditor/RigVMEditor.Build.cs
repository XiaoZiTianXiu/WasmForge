// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class RigVMEditor : ModuleRules
{
    public RigVMEditor(ReadOnlyTargetRules Target) : base(Target)
    {
	    CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;

        PublicDependencyModuleNames.AddRange(
            new string[] {
                "Core",
                "CoreUObject",
                "Engine",
                "RigVM",
                "RigVMDeveloper",
                "SlateCore",
                "BlueprintGraph",
                "GraphEditor",
                "UnrealEd",
                "Slate",
                "SlateCore",
                "AssetTools",
                "RenderCore",
                "RHI",
                "UMG",
                "InputCore",
                "ToolWidgets",
                "KismetCompiler",
                "KismetWidgets",
                "AnimationWidgets",
                "ApplicationCore",
                "AppFramework",
                "AnimationCore",
                "PropertyEditor",
                "ToolMenus",
                "MessageLog",
                "StructUtilsEditor",
                "ContentBrowser",
                "ContentBrowserData",
                "EditorFramework",
                "AnimationEditorWidgets",
                "WidgetRegistration",
                "TraceAnalysis",
                "TraceLog",
                "TraceServices",
                "RewindDebuggerInterface",
                "GameplayInsights",
				"Scribble",
				"ScribbleEditor",
				"PythonScriptPlugin"
            }
		);
        
        bool bAddBlueprintEditorDependency = true;
        PublicDefinitions.Add("WITH_RIGVMLEGACYEDITOR=" + (bAddBlueprintEditorDependency ? '1' : '0'));
        if (bAddBlueprintEditorDependency)
        {
			PublicDependencyModuleNames.Add("Kismet");
		}
        else
        {
	        PrivateDependencyModuleNames.AddRange(new string[]
	        {
		        "ApplicationCore",
		        "FieldNotification",
		        "InputCore",
		        "Json",
		        "JsonUtilities",
		        "ToolWidgets",
		        "TraceLog",
		        "WorkspaceMenuStructure"
	        });
        }
	}
}
