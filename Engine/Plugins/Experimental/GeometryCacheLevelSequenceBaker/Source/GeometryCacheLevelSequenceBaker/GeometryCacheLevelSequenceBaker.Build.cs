// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class GeometryCacheLevelSequenceBaker : ModuleRules
{
	public GeometryCacheLevelSequenceBaker(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicIncludePaths.AddRange(
			new string[] {
				// ... add public include paths required here ...
			}
			);
				
		
		PrivateIncludePaths.AddRange(
			new string[] {
				// ... add other private include paths required here ...
			}
			);
			
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"AsyncFunctionResult",
				"EditorSubsystem",
				"Engine",
				"MovieScene",
				"ToolsetCore",
				// ... add other public dependencies that you statically link with here ...
			}
			);


		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetTools",
				"Slate",
				"SlateCore", 
				"Sequencer", 
				"SequencerScripting",
				"SequencerCore",
				"GeometryCache", 
				"LevelSequence", 
				"LevelSequenceEditor",
				"UnrealEd",
				"InputCore",
				"MeshDescription",
				"StaticMeshDescription",
				// ... add private dependencies that you statically link with here ...	
			}
			);
		
		
		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				// ... add any modules that your module loads dynamically here ...
			}
			);
	}
}
