// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class EditorTRSGizmoTests : ModuleRules
{
    public EditorTRSGizmoTests(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "AutomationDriver",
                "Core",
                "CoreUObject",
                "CQTest",
                "EditorInteractiveToolsFramework",
                "Engine",
                "InputCore",
                "InteractiveToolsFramework",
                "Json",
                "MessageLog",
                "Networking",
                "Slate",
                "SlateCore",
                "TypedElementFramework",
                "TypedElementRuntime",
                "UnrealEd", 
                "WebSockets",
            }
        );
    }
}
