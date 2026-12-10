// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "AnimNodes/AnimNode_PoseDriver.h"
#include "Animation/Skeleton.h"
#include "BoneContainer.h"
#include "ReferenceSkeleton.h"
#include "RBF/RBFSolver.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

// A LOD can strip a source bone that the mesh still has. The bone reference then has a valid mesh index but an invalid
// compact pose index. Building the RBF targets relative to the ref pose must skip that bone instead of reading the ref
// pose at compact index -1 (UE-409851).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodePoseDriverStrippedSourceBoneTest, "System.Engine.Animation.PoseDriver.StrippedSourceBone", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimNodePoseDriverStrippedSourceBoneTest::RunTest(const FString& Parameters)
{
	const FName PresentBoneName(TEXT("PresentBone"));
	const FName StrippedBoneName(TEXT("StrippedBone"));
	const FVector PresentBoneRefTranslation(10.0, 0.0, 0.0);
	const FVector StrippedBoneRefTranslation(0.0, 20.0, 0.0);

	TStrongObjectPtr<USkeleton> Skeleton(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));
	{
		// The modifier rebuilds the reference skeleton in its destructor, so close its scope before the skeleton is used
		FReferenceSkeletonModifier SkeletonModifier(Skeleton.Get());
		SkeletonModifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
		SkeletonModifier.Add(FMeshBoneInfo(PresentBoneName, PresentBoneName.ToString(), 0), FTransform(PresentBoneRefTranslation));
		SkeletonModifier.Add(FMeshBoneInfo(StrippedBoneName, StrippedBoneName.ToString(), 0), FTransform(StrippedBoneRefTranslation));
	}

	// The required bones of this LOD exclude the stripped bone (index 2)
	const TArray<FBoneIndexType> RequiredBoneIndices = { 0, 1 };
	const FBoneContainer BoneContainer(RequiredBoneIndices, UE::Anim::FCurveFilterSettings(), *Skeleton.Get());
	if (!TestTrue(TEXT("Bone container is valid"), BoneContainer.IsValid()))
	{
		return false;
	}

	FAnimNode_PoseDriver PoseDriver;
	PoseDriver.DriveSource = EPoseDriverSource::Translation;
	PoseDriver.bEvalFromRefPose = true;
	PoseDriver.SourceBones = { FBoneReference(PresentBoneName), FBoneReference(StrippedBoneName) };
	for (FBoneReference& SourceBone : PoseDriver.SourceBones)
	{
		SourceBone.Initialize(BoneContainer);
	}

	// Confirm the setup that triggers the crash: the stripped bone is in the skeleton but not in the compact pose
	TestTrue(TEXT("Present bone is valid to evaluate"), PoseDriver.SourceBones[0].IsValidToEvaluate(BoneContainer));
	TestTrue(TEXT("Stripped bone has a valid setup"), PoseDriver.SourceBones[1].HasValidSetup());
	TestFalse(TEXT("Stripped bone is not valid to evaluate"), PoseDriver.SourceBones[1].IsValidToEvaluate(BoneContainer));

	FPoseDriverTarget PoseTarget;
	PoseTarget.BoneTransforms.SetNum(2);
	PoseTarget.BoneTransforms[0].TargetTranslation = PresentBoneRefTranslation + FVector(5.0, 0.0, 0.0);
	PoseTarget.BoneTransforms[1].TargetTranslation = StrippedBoneRefTranslation + FVector(0.0, 5.0, 0.0);
	PoseDriver.PoseTargets.Add(PoseTarget);

	TArray<FRBFTarget> RBFTargets;
	PoseDriver.GetRBFTargets(RBFTargets, &BoneContainer);

	if (!TestEqual(TEXT("Target count"), RBFTargets.Num(), 1))
	{
		return false;
	}

	if (!TestEqual(TEXT("Target dimensions"), RBFTargets[0].GetDimensions(), 6))
	{
		return false;
	}

	// The present bone target is relative to its ref pose
	const TArray<float>& TargetValues = RBFTargets[0].Values;
	TestEqual(TEXT("Present bone target relative to ref pose"), FVector(TargetValues[0], TargetValues[1], TargetValues[2]), FVector(5.0, 0.0, 0.0));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
