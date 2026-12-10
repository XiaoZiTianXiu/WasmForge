// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MetaHumanIdentity : ModuleRules
{
	public MetaHumanIdentity(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"CoreUObject",
			"Engine",
			"SlateCore",
			"GeometryFramework",
			"MetaHumanCore",
			"MetaHumanCaptureData",
			"MetaHumanPipelineCore",
			"MetaHumanCoreTechLib",
			"Json",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"ImgMedia",
			"GeometryCore",
			"RigLogicModule",
			"MeshConversion",
			"MeshDescription",
			"SkeletalMeshDescription",
			"StaticMeshDescription",
			"Projects",
			"JsonUtilities",
			"MetaHumanFaceContourTracker",
			"MetaHumanFaceFittingSolver",
			"MetaHumanFaceAnimationSolver",
			"MetaHumanConfig",
			"MetaHumanPipeline",
			"CameraCalibrationCore",
			"InterchangeDNA",
			"CaptureDataCore",
			"MetaHumanCoreTech",
		});

		if (Target.Type == TargetType.Editor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
			PrivateDependencyModuleNames.Add("SkeletalMeshUtilitiesCommon");
			PrivateDependencyModuleNames.Add("Slate");
			PrivateDependencyModuleNames.Add("ControlRigDeveloper");
			PrivateDependencyModuleNames.Add("MetaHumanCaptureDataEditor");
			PublicDependencyModuleNames.Add("MetaHumanSDKEditor");
		}
	}
}