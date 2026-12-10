// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	public class Composure : ModuleRules
	{
		public Composure(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateIncludePathModuleNames.AddRange(
				new string[] {
					"Engine",
				}
				);
            
            PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"CameraCalibrationCore",
					"CinematicCamera",
					"Core",
                    "CoreUObject",
                    "Engine",
					"LensComponent",
					"MediaIOCore",
					"MovieScene",
					"MovieSceneTracks",
					"OpenColorIO",
					"TimeManagement",
                }
				);

            PrivateDependencyModuleNames.AddRange(
                new string[]
                {
					// Removed dependency, until the MediaFrameworkUtilities plugin is available for all platforms
                    //"MediaFrameworkUtilities",

					"ImageWriteQueue",
					"MediaAssets",
					"MovieSceneCapture",
					"RHI",
				}
				);

            if (Target.bBuildEditor == true)
            {
                PrivateDependencyModuleNames.AddRange(
					new string[]
                    {
						"ActorLayerUtilities",
						"EditorFramework",
						"Slate",
						"SlateCore",
						"UnrealEd",
					}
					);
            }

			// TODO: Use proper module reference (currently cannot reference editor module for non-editor target)
			PrivateIncludePaths.Add(Path.Combine(GetModuleDirectory("ComposureLayersEditor"), "Public")); // ICompElementManager.h & CompElementEditorModule.h
		}
	}
}
