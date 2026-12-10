// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
    public class MediaProfileEditor : ModuleRules
    {
        public MediaProfileEditor(ReadOnlyTargetRules Target) : base(Target)
        {
            PublicDependencyModuleNames.AddRange(
                new string[]
                {
                    "Core",
                }
            );

            PrivateDependencyModuleNames.AddRange(
                new string[]
                {
                    "AssetDefinition",
                    "CoreUObject",
                    "Engine",
                    "MediaAssets",
                    "MediaIOCore",
                    "MediaIOEditor",
                    "MediaPlayerEditor",
                    "MediaProfile",
                    "Projects",
                    "PropertyEditor",
                    "Slate",
                    "SlateCore",
                    "UnrealEd"
                }
            );
        }
    }
}