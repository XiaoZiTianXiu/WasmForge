// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.IO;
using System.Linq;

namespace UnrealBuildTool.Rules
{
	public class USDStage : ModuleRules
	{
		public USDStage(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"USDSchemas" // Has to be a public dependency because the stage actor has an FUsdInfoCache member
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AnimationCore",
					"CinematicCamera",
					"ControlRig",
					"Core",
					"CoreUObject",
					"Engine",
					"GeometryCache",
					"GeometryCacheTracks",
					"GeometryCacheUSD",
					"HairStrandsCore",
					"LevelSequence",
					"LiveLinkComponents", // For tracking edits to LiveLinkComponentController properties and writing to USD
					"LiveLinkInterface",
					"MeshDescription",
					"MovieScene",
					"MovieSceneTracks",
					"Niagara",	// Needed by GroomComponent.h
					"RigVM",
					"Slate",
					"SlateCore",
					"StaticMeshDescription",
					"UniversalObjectLocator",
					"UnrealUSDWrapper",
					"USDClasses",
					"USDUtilities",
				}
			);

			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"BlueprintGraph", // For setting up the Sequencer Dynamic Binding blueprint graphs
						"ControlRigDeveloper",
						"DeveloperToolSettings",
						"EditorStyle", // For the font style on the stage actor customization
						"InputCore", // For keyboard control on the widget in the stage actor customization
						"Kismet", // For setting up the Sequencer Dynamic Binding blueprint graphs
						"LevelSequenceEditor",
						"MovieSceneTools",
						"PropertyEditor", // For the stage actor's details customization
						"RigVMDeveloper",
						"SceneOutliner", // For drag and drop operations on the Universal Object Locator editor
						"Sequencer",
						"UniversalObjectLocatorEditor",
						"UnrealEd",
						"USDClassesEditor",
					}
				);
			}

			UnrealUSDWrapper.CheckAndSetupUsdSdk(Target, this);
		}
	}
}
