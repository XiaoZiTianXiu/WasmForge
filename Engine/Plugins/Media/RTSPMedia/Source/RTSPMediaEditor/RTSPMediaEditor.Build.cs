// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class RTSPMediaEditor : ModuleRules
{
    public RTSPMediaEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PrivateDependencyModuleNames.AddRange(new string[]
        {
            "AssetDefinition",
            "Core",
            "CoreUObject",
            "MediaPlayerEditor",
            "Projects",
            "RTSPMedia",
            "Slate",
            "SlateCore",
            "UnrealEd"
        });
    }
}