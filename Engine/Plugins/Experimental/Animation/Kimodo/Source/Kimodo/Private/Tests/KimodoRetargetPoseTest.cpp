// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Engine/SkeletalMesh.h"
#include "KimodoPoseGenerator.h"
#include "Math/Transform.h"
#include "Misc/AutomationTest.h"
#include "ReferenceSkeleton.h"
#include "Templates/Tuple.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

// 1. Build a SOMA to UEFN, Manny, or UE4 automatic retarget pair with Kimodo's chain patches.
// 2. Generate three poses with global shoulder rotations of zero, 15, and 30 degrees and retarget all samples.
// 3. Compare each left and right shoulder to arm slope with the source, allowing at most two degrees of error.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FKimodoShoulderRetargetPoseTest,
	"Animation.AnimGenOffline.Kimodo.Retarget.ShoulderMotion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FKimodoShoulderRetargetPoseTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("UEFN"), TEXT("Manny"), TEXT("UE4")};
	Commands = Names;
}

bool FKimodoShoulderRetargetPoseTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	const UKimodoPoseGenerator* Generator = GetDefault<UKimodoPoseGenerator>();
	TStrongObjectPtr<USkeletalMesh> SourceMesh(Cast<USkeletalMesh>(Generator->GetGenerationSkeletalMeshPath().TryLoad()));
	const TCHAR* TargetPath = Parameters == TEXT("UEFN") ? Tests::TestAssetPaths::UEFNMannequinMesh
		: Parameters == TEXT("UE4") ? Tests::TestAssetPaths::UE4MannequinMesh : Tests::TestAssetPaths::MannyMesh;
	TStrongObjectPtr<USkeletalMesh> TargetMesh(LoadObject<USkeletalMesh>(nullptr, TargetPath));
	if (!TestNotNull(TEXT("SOMA mesh"), SourceMesh.Get()) || !TestNotNull(TEXT("Target mesh"), TargetMesh.Get()) || !SourceMesh || !TargetMesh)
	{
		return false;
	}

	FAnimGenOfflineRetargetCache* Cache = FAnimGenOfflineModule::GetRetargetCache();
	if (!TestNotNull(TEXT("Retarget cache"), Cache) || !Cache)
	{
		return false;
	}
	const FAnimGenOfflineRetargetPair* Pair = Cache->GetOrBuild(
		SourceMesh.Get(), TargetMesh.Get(), Generator->GetRetargetChainPatches());
	if (!TestTrue(TEXT("SOMA retarget pair builds"), Pair && Pair->bIsValid) || !Pair || !Pair->ForwardRetargeter)
	{
		return false;
	}

	const FReferenceSkeleton& Skeleton = SourceMesh->GetRefSkeleton();
	const int32 LeftShoulderIndex = Skeleton.FindBoneIndex(FName("LeftShoulder"));
	const int32 RightShoulderIndex = Skeleton.FindBoneIndex(FName("RightShoulder"));
	if (!TestTrue(TEXT("SOMA shoulders exist"), LeftShoulderIndex != INDEX_NONE && RightShoulderIndex != INDEX_NONE))
	{
		return false;
	}

	FAnimGenOfflineTargetPoseData Input;
	Input.BoneNames.Reserve(Skeleton.GetNum());
	for (int32 BoneIndex = 0; BoneIndex < Skeleton.GetNum(); ++BoneIndex)
	{
		Input.BoneNames.Add(Skeleton.GetBoneName(BoneIndex));
	}
	const double ShoulderAngles[] = {0.0, 15.0, 30.0};
	Input.PoseKeyframes.SetNum(UE_ARRAY_COUNT(ShoulderAngles));
	TArray<FTransform> GlobalPose;
	GlobalPose.SetNum(Skeleton.GetNum());
	for (int32 FrameIndex = 0; FrameIndex < Input.PoseKeyframes.Num(); ++FrameIndex)
	{
		FAnimGenOfflineTargetPoseKeyframe& Key = Input.PoseKeyframes[FrameIndex];
		Key.FrameIndex = FrameIndex;
		Key.KeyTick = FFrameNumber(FrameIndex * 800);
		Key.BonePositions.Reserve(Skeleton.GetNum());
		Key.BoneRotations.Reserve(Skeleton.GetNum());
		for (int32 BoneIndex = 0; BoneIndex < Skeleton.GetNum(); ++BoneIndex)
		{
			const int32 ParentIndex = Skeleton.GetParentIndex(BoneIndex);
			const FTransform ParentTransform = ParentIndex == INDEX_NONE ? FTransform::Identity : GlobalPose[ParentIndex];
			GlobalPose[BoneIndex] = Skeleton.GetRefBonePose()[BoneIndex] * ParentTransform;
			if (BoneIndex == LeftShoulderIndex || BoneIndex == RightShoulderIndex)
			{
				const FName ArmName = BoneIndex == LeftShoulderIndex ? FName("LeftArm") : FName("RightArm");
				const int32 ArmIndex = Skeleton.FindBoneIndex(ArmName);
				const FVector ArmDirection = GlobalPose[BoneIndex].TransformVectorNoScale(Skeleton.GetRefBonePose()[ArmIndex].GetLocation()).GetSafeNormal();
				const FVector RotationAxis = FVector::CrossProduct(ArmDirection, FVector::DownVector).GetSafeNormal();
				const FQuat Motion(RotationAxis, FMath::DegreesToRadians(ShoulderAngles[FrameIndex]));
				GlobalPose[BoneIndex].SetRotation(Motion * GlobalPose[BoneIndex].GetRotation());
			}
			Key.BonePositions.Add(FVector3f(GlobalPose[BoneIndex].GetLocation()));
			Key.BoneRotations.Add(FQuat4f(GlobalPose[BoneIndex].GetRotation()));
		}
	}

	FAnimGenOfflineTargetPoseData Output;
	if (!TestTrue(TEXT("SOMA shoulder poses retarget"), RetargetTargetPoseData(*Pair->ForwardRetargeter, Input, Output)) ||
		!TestEqual(TEXT("All motion samples retained"), Output.PoseKeyframes.Num(), Input.PoseKeyframes.Num()))
	{
		return false;
	}

	struct FShoulderBones
	{
		FName SourceShoulder;
		FName SourceArm;
		FName TargetShoulder;
		FName TargetArm;
	};
	const FShoulderBones Shoulders[] = {
		{FName("LeftShoulder"), FName("LeftArm"), FName("clavicle_l"), FName("upperarm_l")},
		{FName("RightShoulder"), FName("RightArm"), FName("clavicle_r"), FName("upperarm_r")}
	};
	for (const FShoulderBones& Shoulder : Shoulders)
	{
		const int32 SourceShoulderIndex = Input.BoneNames.IndexOfByKey(Shoulder.SourceShoulder);
		const int32 SourceArmIndex = Input.BoneNames.IndexOfByKey(Shoulder.SourceArm);
		const int32 TargetShoulderIndex = Output.BoneNames.IndexOfByKey(Shoulder.TargetShoulder);
		const int32 TargetArmIndex = Output.BoneNames.IndexOfByKey(Shoulder.TargetArm);
		if (!TestTrue(TEXT("Shoulder output bones exist"), SourceArmIndex != INDEX_NONE &&
			TargetShoulderIndex != INDEX_NONE && TargetArmIndex != INDEX_NONE))
		{
			return false;
		}
		for (int32 FrameIndex = 0; FrameIndex < Input.PoseKeyframes.Num(); ++FrameIndex)
		{
			const FAnimGenOfflineTargetPoseKeyframe& SourceKey = Input.PoseKeyframes[FrameIndex];
			const FAnimGenOfflineTargetPoseKeyframe& TargetKey = Output.PoseKeyframes[FrameIndex];
			const FVector SourceDirection = FVector(SourceKey.BonePositions[SourceArmIndex] - SourceKey.BonePositions[SourceShoulderIndex]).GetSafeNormal();
			const FVector TargetDirection = FVector(TargetKey.BonePositions[TargetArmIndex] - TargetKey.BonePositions[TargetShoulderIndex]).GetSafeNormal();
			const double SourceSlope = FMath::RadiansToDegrees(FMath::Asin(SourceDirection.Z));
			const double TargetSlope = FMath::RadiansToDegrees(FMath::Asin(TargetDirection.Z));
			TestTrue(*FString::Printf(TEXT("%s sample %d preserves shoulder slope (source %.3f, target %.3f)"),
				*Shoulder.TargetShoulder.ToString(), FrameIndex, SourceSlope, TargetSlope), FMath::Abs(SourceSlope - TargetSlope) < 2.0);
		}
	}
	return true;
}

// 1. Build a SOMA to UEFN, Manny, or UE4 automatic retarget pair with Kimodo's chain patches.
// 2. Retarget the SOMA reference pose, which is an upright stand, onto the character.
// 3. Compare the global rotation of the character pelvis, every spine bone the character has, the neck and the head with the character reference pose, allowing at most 2 degrees.
// 4. Compare the head position relative to the pelvis with the character reference pose, allowing at most 1 centimeter.
// 5. Compare how far each shoulder joint sits in front of the pelvis with the character reference pose, allowing at most 1 centimeter.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FKimodoReferencePostureRetargetTest,
	"Animation.AnimGenOffline.Kimodo.Retarget.ReferencePosture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FKimodoReferencePostureRetargetTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("UEFN"), TEXT("Manny"), TEXT("UE4")};
	Commands = Names;
}

bool FKimodoReferencePostureRetargetTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	const UKimodoPoseGenerator* Generator = GetDefault<UKimodoPoseGenerator>();
	TStrongObjectPtr<USkeletalMesh> SourceMesh(Cast<USkeletalMesh>(Generator->GetGenerationSkeletalMeshPath().TryLoad()));
	const TCHAR* TargetPath = Parameters == TEXT("UEFN") ? Tests::TestAssetPaths::UEFNMannequinMesh
		: Parameters == TEXT("UE4") ? Tests::TestAssetPaths::UE4MannequinMesh : Tests::TestAssetPaths::MannyMesh;
	TStrongObjectPtr<USkeletalMesh> TargetMesh(LoadObject<USkeletalMesh>(nullptr, TargetPath));
	if (!TestNotNull(TEXT("SOMA mesh"), SourceMesh.Get()) || !TestNotNull(TEXT("Target mesh"), TargetMesh.Get()) || !SourceMesh || !TargetMesh)
	{
		return false;
	}

	FAnimGenOfflineRetargetCache* Cache = FAnimGenOfflineModule::GetRetargetCache();
	if (!TestNotNull(TEXT("Retarget cache"), Cache) || !Cache)
	{
		return false;
	}
	const FAnimGenOfflineRetargetPair* Pair = Cache->GetOrBuild(
		SourceMesh.Get(), TargetMesh.Get(), Generator->GetRetargetChainPatches());
	if (!TestTrue(TEXT("SOMA retarget pair builds"), Pair && Pair->bIsValid) || !Pair || !Pair->ForwardRetargeter)
	{
		return false;
	}

	const auto BuildReferencePose = [](const FReferenceSkeleton& Skeleton, TArray<FTransform>& OutGlobalPose)
	{
		OutGlobalPose.SetNum(Skeleton.GetNum());
		for (int32 BoneIndex = 0; BoneIndex < Skeleton.GetNum(); ++BoneIndex)
		{
			const int32 ParentIndex = Skeleton.GetParentIndex(BoneIndex);
			const FTransform& LocalTransform = Skeleton.GetRefBonePose()[BoneIndex];
			OutGlobalPose[BoneIndex] = ParentIndex == INDEX_NONE ? LocalTransform : LocalTransform * OutGlobalPose[ParentIndex];
		}
	};
	const FReferenceSkeleton& SourceSkeleton = SourceMesh->GetRefSkeleton();
	const FReferenceSkeleton& TargetSkeleton = TargetMesh->GetRefSkeleton();
	TArray<FTransform> SourceReferencePose;
	TArray<FTransform> TargetReferencePose;
	BuildReferencePose(SourceSkeleton, SourceReferencePose);
	BuildReferencePose(TargetSkeleton, TargetReferencePose);

	FAnimGenOfflineTargetPoseData Input;
	Input.BoneNames.Reserve(SourceSkeleton.GetNum());
	Input.PoseKeyframes.SetNum(1);
	FAnimGenOfflineTargetPoseKeyframe& InputKey = Input.PoseKeyframes[0];
	InputKey.BonePositions.Reserve(SourceSkeleton.GetNum());
	InputKey.BoneRotations.Reserve(SourceSkeleton.GetNum());
	for (int32 BoneIndex = 0; BoneIndex < SourceSkeleton.GetNum(); ++BoneIndex)
	{
		Input.BoneNames.Add(SourceSkeleton.GetBoneName(BoneIndex));
		InputKey.BonePositions.Add(FVector3f(SourceReferencePose[BoneIndex].GetLocation()));
		InputKey.BoneRotations.Add(FQuat4f(SourceReferencePose[BoneIndex].GetRotation()));
	}

	FAnimGenOfflineTargetPoseData Output;
	if (!TestTrue(TEXT("SOMA reference pose retargets"), RetargetTargetPoseData(*Pair->ForwardRetargeter, Input, Output)) ||
		!TestEqual(TEXT("One pose retained"), Output.PoseKeyframes.Num(), 1))
	{
		return false;
	}
	const FAnimGenOfflineTargetPoseKeyframe& OutputKey = Output.PoseKeyframes[0];

	constexpr double MaxRotationDegrees = 2.0;
	constexpr double MaxHeadShift = 1.0;
	const FName TorsoBones[] = {FName("pelvis"), FName("spine_01"), FName("spine_02"), FName("spine_03"), FName("spine_04"), FName("spine_05"),
		FName("neck_01"), FName("head")};
	const FName OptionalTorsoBones[] = {FName("spine_04"), FName("spine_05")};
	for (const FName& BoneName : TorsoBones)
	{
		const int32 ReferenceIndex = TargetSkeleton.FindBoneIndex(BoneName);
		const int32 OutputIndex = Output.BoneNames.IndexOfByKey(BoneName);
		if (ReferenceIndex == INDEX_NONE && MakeArrayView(OptionalTorsoBones).Contains(BoneName))
		{
			continue;
		}
		if (!TestTrue(*FString::Printf(TEXT("%s exists"), *BoneName.ToString()), ReferenceIndex != INDEX_NONE && OutputIndex != INDEX_NONE))
		{
			return false;
		}
		const double RotationDegrees = FMath::RadiansToDegrees(
			FQuat(OutputKey.BoneRotations[OutputIndex]).AngularDistance(TargetReferencePose[ReferenceIndex].GetRotation()));
		TestTrue(*FString::Printf(TEXT("%s stays at its reference rotation (%.3f degrees off)"), *BoneName.ToString(), RotationDegrees),
			RotationDegrees < MaxRotationDegrees);
	}

	const int32 PelvisIndex = TargetSkeleton.FindBoneIndex(FName("pelvis"));
	const int32 HeadIndex = TargetSkeleton.FindBoneIndex(FName("head"));
	const int32 OutputPelvisIndex = Output.BoneNames.IndexOfByKey(FName("pelvis"));
	const int32 OutputHeadIndex = Output.BoneNames.IndexOfByKey(FName("head"));
	if (!TestTrue(TEXT("Pelvis and head exist"), PelvisIndex != INDEX_NONE && HeadIndex != INDEX_NONE &&
		OutputPelvisIndex != INDEX_NONE && OutputHeadIndex != INDEX_NONE))
	{
		return false;
	}
	const FVector ReferenceHeadOffset = TargetReferencePose[HeadIndex].GetLocation() - TargetReferencePose[PelvisIndex].GetLocation();
	const FVector OutputHeadOffset = FVector(OutputKey.BonePositions[OutputHeadIndex] - OutputKey.BonePositions[OutputPelvisIndex]);
	const double HeadShift = FVector::Dist(ReferenceHeadOffset, OutputHeadOffset);
	TestTrue(*FString::Printf(TEXT("Head stays above the pelvis as in the reference pose (%.3f cm off)"), HeadShift), HeadShift < MaxHeadShift);

	constexpr double MaxShoulderShift = 1.0;
	const FName ShoulderBones[] = {FName("upperarm_l"), FName("upperarm_r")};
	for (const FName& BoneName : ShoulderBones)
	{
		const int32 ReferenceIndex = TargetSkeleton.FindBoneIndex(BoneName);
		const int32 OutputIndex = Output.BoneNames.IndexOfByKey(BoneName);
		if (!TestTrue(*FString::Printf(TEXT("%s exists"), *BoneName.ToString()), ReferenceIndex != INDEX_NONE && OutputIndex != INDEX_NONE))
		{
			return false;
		}
		const double ReferenceForward = TargetReferencePose[ReferenceIndex].GetLocation().Y - TargetReferencePose[PelvisIndex].GetLocation().Y;
		const double OutputForward = OutputKey.BonePositions[OutputIndex].Y - OutputKey.BonePositions[OutputPelvisIndex].Y;
		const double ShoulderShift = FMath::Abs(OutputForward - ReferenceForward);
		TestTrue(*FString::Printf(TEXT("%s stays in place fore and aft (%.3f cm off)"), *BoneName.ToString(), ShoulderShift),
			ShoulderShift < MaxShoulderShift);
	}
	return true;
}

// 1. Build a SOMA to UEFN, Manny, or UE4 automatic retarget pair with Kimodo's chain patches.
// 2. Pose SOMA from its reference pose with the lower back leaning 8 degrees back at Spine2 and the rib cage 4 degrees forward at Chest, then retarget it.
// 3. Measure how far the base of the neck moved forward of the pelvis from the reference pose, on SOMA and on the character.
// 4. Verify the character's neck moved the way SOMA's did, allowing at most 1.25 centimeters of difference.
// 5. Verify the character's second spine bone leans back with SOMA's lower back and its last spine bone leans forward with SOMA's rib cage, allowing at most 2 degrees of difference each.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FKimodoRibCageRetargetTest,
	"Animation.AnimGenOffline.Kimodo.Retarget.RibCagePlacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FKimodoRibCageRetargetTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("UEFN"), TEXT("Manny"), TEXT("UE4")};
	Commands = Names;
}

bool FKimodoRibCageRetargetTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	const UKimodoPoseGenerator* Generator = GetDefault<UKimodoPoseGenerator>();
	TStrongObjectPtr<USkeletalMesh> SourceMesh(Cast<USkeletalMesh>(Generator->GetGenerationSkeletalMeshPath().TryLoad()));
	const TCHAR* TargetPath = Parameters == TEXT("UEFN") ? Tests::TestAssetPaths::UEFNMannequinMesh
		: Parameters == TEXT("UE4") ? Tests::TestAssetPaths::UE4MannequinMesh : Tests::TestAssetPaths::MannyMesh;
	TStrongObjectPtr<USkeletalMesh> TargetMesh(LoadObject<USkeletalMesh>(nullptr, TargetPath));
	if (!TestNotNull(TEXT("SOMA mesh"), SourceMesh.Get()) || !TestNotNull(TEXT("Target mesh"), TargetMesh.Get()) || !SourceMesh || !TargetMesh)
	{
		return false;
	}

	FAnimGenOfflineRetargetCache* Cache = FAnimGenOfflineModule::GetRetargetCache();
	if (!TestNotNull(TEXT("Retarget cache"), Cache) || !Cache)
	{
		return false;
	}
	const FAnimGenOfflineRetargetPair* Pair = Cache->GetOrBuild(
		SourceMesh.Get(), TargetMesh.Get(), Generator->GetRetargetChainPatches());
	if (!TestTrue(TEXT("SOMA retarget pair builds"), Pair && Pair->bIsValid) || !Pair || !Pair->ForwardRetargeter)
	{
		return false;
	}

	const FReferenceSkeleton& SourceSkeleton = SourceMesh->GetRefSkeleton();
	const FReferenceSkeleton& TargetSkeleton = TargetMesh->GetRefSkeleton();
	const int32 SourcePelvisIndex = SourceSkeleton.FindBoneIndex(FName("Hips"));
	const int32 LowerBackIndex = SourceSkeleton.FindBoneIndex(FName("Spine2"));
	const int32 RibCageIndex = SourceSkeleton.FindBoneIndex(FName("Chest"));
	const int32 SourceNeckIndex = SourceSkeleton.FindBoneIndex(FName("Neck1"));
	const int32 TargetPelvisIndex = TargetSkeleton.FindBoneIndex(FName("pelvis"));
	const int32 TargetNeckIndex = TargetSkeleton.FindBoneIndex(FName("neck_01"));
	if (!TestTrue(TEXT("Torso bones exist"), SourcePelvisIndex != INDEX_NONE && LowerBackIndex != INDEX_NONE && RibCageIndex != INDEX_NONE &&
		SourceNeckIndex != INDEX_NONE && TargetPelvisIndex != INDEX_NONE && TargetNeckIndex != INDEX_NONE))
	{
		return false;
	}

	// A lean rotates about the axis that runs from side to side through the character, and a positive angle leans back.
	constexpr double LowerBackLeanDegrees = 8.0;
	constexpr double RibCageLeanDegrees = -4.0;
	const auto BuildSourcePose = [&SourceSkeleton, LowerBackIndex, RibCageIndex](double LowerBackDegrees, double RibCageDegrees, TArray<FTransform>& OutGlobalPose)
	{
		const FQuat LowerBackLean(FVector::XAxisVector, FMath::DegreesToRadians(LowerBackDegrees));
		const FQuat RibCageLean(FVector::XAxisVector, FMath::DegreesToRadians(RibCageDegrees - LowerBackDegrees));
		OutGlobalPose.SetNum(SourceSkeleton.GetNum());
		for (int32 BoneIndex = 0; BoneIndex < SourceSkeleton.GetNum(); ++BoneIndex)
		{
			const int32 ParentIndex = SourceSkeleton.GetParentIndex(BoneIndex);
			const FTransform& LocalTransform = SourceSkeleton.GetRefBonePose()[BoneIndex];
			OutGlobalPose[BoneIndex] = ParentIndex == INDEX_NONE ? LocalTransform : LocalTransform * OutGlobalPose[ParentIndex];
			if (BoneIndex == LowerBackIndex)
			{
				OutGlobalPose[BoneIndex].SetRotation(LowerBackLean * OutGlobalPose[BoneIndex].GetRotation());
			}
			else if (BoneIndex == RibCageIndex)
			{
				OutGlobalPose[BoneIndex].SetRotation(RibCageLean * OutGlobalPose[BoneIndex].GetRotation());
			}
		}
	};
	TArray<FTransform> SourceReferencePose;
	TArray<FTransform> SourcePose;
	BuildSourcePose(0.0, 0.0, SourceReferencePose);
	BuildSourcePose(LowerBackLeanDegrees, RibCageLeanDegrees, SourcePose);

	FAnimGenOfflineTargetPoseData Input;
	Input.BoneNames.Reserve(SourceSkeleton.GetNum());
	Input.PoseKeyframes.SetNum(1);
	FAnimGenOfflineTargetPoseKeyframe& InputKey = Input.PoseKeyframes[0];
	InputKey.BonePositions.Reserve(SourceSkeleton.GetNum());
	InputKey.BoneRotations.Reserve(SourceSkeleton.GetNum());
	for (int32 BoneIndex = 0; BoneIndex < SourceSkeleton.GetNum(); ++BoneIndex)
	{
		Input.BoneNames.Add(SourceSkeleton.GetBoneName(BoneIndex));
		InputKey.BonePositions.Add(FVector3f(SourcePose[BoneIndex].GetLocation()));
		InputKey.BoneRotations.Add(FQuat4f(SourcePose[BoneIndex].GetRotation()));
	}

	FAnimGenOfflineTargetPoseData Output;
	if (!TestTrue(TEXT("SOMA torso pose retargets"), RetargetTargetPoseData(*Pair->ForwardRetargeter, Input, Output)) ||
		!TestEqual(TEXT("One pose retained"), Output.PoseKeyframes.Num(), 1))
	{
		return false;
	}
	const FAnimGenOfflineTargetPoseKeyframe& OutputKey = Output.PoseKeyframes[0];
	const int32 OutputPelvisIndex = Output.BoneNames.IndexOfByKey(FName("pelvis"));
	const int32 OutputNeckIndex = Output.BoneNames.IndexOfByKey(FName("neck_01"));
	if (!TestTrue(TEXT("Output torso bones exist"), OutputPelvisIndex != INDEX_NONE && OutputNeckIndex != INDEX_NONE))
	{
		return false;
	}

	FTransform TargetPelvisReference = TargetSkeleton.GetRefBonePose()[TargetPelvisIndex];
	for (int32 ParentIndex = TargetSkeleton.GetParentIndex(TargetPelvisIndex); ParentIndex != INDEX_NONE; ParentIndex = TargetSkeleton.GetParentIndex(ParentIndex))
	{
		TargetPelvisReference *= TargetSkeleton.GetRefBonePose()[ParentIndex];
	}
	FTransform TargetNeckReference = TargetSkeleton.GetRefBonePose()[TargetNeckIndex];
	for (int32 ParentIndex = TargetSkeleton.GetParentIndex(TargetNeckIndex); ParentIndex != INDEX_NONE; ParentIndex = TargetSkeleton.GetParentIndex(ParentIndex))
	{
		TargetNeckReference *= TargetSkeleton.GetRefBonePose()[ParentIndex];
	}

	constexpr double MaxNeckDifference = 1.25;
	const double SourceNeckShift = (SourcePose[SourceNeckIndex].GetLocation().Y - SourcePose[SourcePelvisIndex].GetLocation().Y) -
		(SourceReferencePose[SourceNeckIndex].GetLocation().Y - SourceReferencePose[SourcePelvisIndex].GetLocation().Y);
	const double TargetNeckShift = (OutputKey.BonePositions[OutputNeckIndex].Y - OutputKey.BonePositions[OutputPelvisIndex].Y) -
		(TargetNeckReference.GetLocation().Y - TargetPelvisReference.GetLocation().Y);
	TestTrue(*FString::Printf(TEXT("Neck follows SOMA's rib cage (SOMA moved %.3f cm forward, the character %.3f cm)"), SourceNeckShift, TargetNeckShift),
		FMath::Abs(TargetNeckShift - SourceNeckShift) < MaxNeckDifference);

	// The last spine bone of the character is spine_05, or spine_03 on a character with a three bone spine.
	constexpr double MaxLeanDifference = 2.0;
	const FName LastSpineBoneName = TargetSkeleton.FindBoneIndex(FName("spine_05")) != INDEX_NONE ? FName("spine_05") : FName("spine_03");
	const TPair<FName, double> ExpectedLeans[] = {{FName("spine_02"), LowerBackLeanDegrees}, {LastSpineBoneName, RibCageLeanDegrees}};
	for (const TPair<FName, double>& ExpectedLean : ExpectedLeans)
	{
		const int32 ReferenceIndex = TargetSkeleton.FindBoneIndex(ExpectedLean.Key);
		const int32 OutputIndex = Output.BoneNames.IndexOfByKey(ExpectedLean.Key);
		if (!TestTrue(*FString::Printf(TEXT("%s exists"), *ExpectedLean.Key.ToString()), ReferenceIndex != INDEX_NONE && OutputIndex != INDEX_NONE))
		{
			return false;
		}
		FTransform ReferenceTransform = TargetSkeleton.GetRefBonePose()[ReferenceIndex];
		for (int32 ParentIndex = TargetSkeleton.GetParentIndex(ReferenceIndex); ParentIndex != INDEX_NONE; ParentIndex = TargetSkeleton.GetParentIndex(ParentIndex))
		{
			ReferenceTransform *= TargetSkeleton.GetRefBonePose()[ParentIndex];
		}
		const FQuat Lean = FQuat(OutputKey.BoneRotations[OutputIndex]) * ReferenceTransform.GetRotation().Inverse();
		const double LeanDegrees = FMath::RadiansToDegrees(Lean.ToRotationVector().X);
		TestTrue(*FString::Printf(TEXT("%s leans with SOMA (%.3f degrees, SOMA %.1f)"), *ExpectedLean.Key.ToString(), LeanDegrees, ExpectedLean.Value),
			FMath::Abs(LeanDegrees - ExpectedLean.Value) < MaxLeanDifference);
	}
	return true;
}

// 1. Build a SOMA to UEFN, Manny, or UE4 automatic retarget pair with Kimodo's chain patches.
// 2. Pose SOMA with the lower back leaning back, the rib cage leaning forward, and the right arm raised with a bent elbow, then retarget it onto the character.
// 3. Send that character pose to SOMA and back onto the character, which is the path a target pose takes.
// 4. Verify the right hand, the left hand, the base of the neck and the head return to where they were relative to the pelvis, allowing at most 0.6 centimeters.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FKimodoTargetRoundTripRetargetTest,
	"Animation.AnimGenOffline.Kimodo.Retarget.TargetRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FKimodoTargetRoundTripRetargetTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("UEFN"), TEXT("Manny"), TEXT("UE4")};
	Commands = Names;
}

bool FKimodoTargetRoundTripRetargetTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	const UKimodoPoseGenerator* Generator = GetDefault<UKimodoPoseGenerator>();
	TStrongObjectPtr<USkeletalMesh> SourceMesh(Cast<USkeletalMesh>(Generator->GetGenerationSkeletalMeshPath().TryLoad()));
	const TCHAR* TargetPath = Parameters == TEXT("UEFN") ? Tests::TestAssetPaths::UEFNMannequinMesh
		: Parameters == TEXT("UE4") ? Tests::TestAssetPaths::UE4MannequinMesh : Tests::TestAssetPaths::MannyMesh;
	TStrongObjectPtr<USkeletalMesh> TargetMesh(LoadObject<USkeletalMesh>(nullptr, TargetPath));
	if (!TestNotNull(TEXT("SOMA mesh"), SourceMesh.Get()) || !TestNotNull(TEXT("Target mesh"), TargetMesh.Get()) || !SourceMesh || !TargetMesh)
	{
		return false;
	}

	FAnimGenOfflineRetargetCache* Cache = FAnimGenOfflineModule::GetRetargetCache();
	if (!TestNotNull(TEXT("Retarget cache"), Cache) || !Cache)
	{
		return false;
	}
	const FAnimGenOfflineRetargetPair* Pair = Cache->GetOrBuild(
		SourceMesh.Get(), TargetMesh.Get(), Generator->GetRetargetChainPatches());
	if (!TestTrue(TEXT("SOMA retarget pair builds"), Pair && Pair->bIsValid) || !Pair || !Pair->ForwardRetargeter || !Pair->ReverseRetargeter)
	{
		return false;
	}

	const FReferenceSkeleton& SourceSkeleton = SourceMesh->GetRefSkeleton();
	const int32 LowerBackIndex = SourceSkeleton.FindBoneIndex(FName("Spine2"));
	const int32 RibCageIndex = SourceSkeleton.FindBoneIndex(FName("Chest"));
	const int32 UpperArmIndex = SourceSkeleton.FindBoneIndex(FName("RightArm"));
	const int32 ForeArmIndex = SourceSkeleton.FindBoneIndex(FName("RightForeArm"));
	if (!TestTrue(TEXT("Posed bones exist"), LowerBackIndex != INDEX_NONE && RibCageIndex != INDEX_NONE &&
		UpperArmIndex != INDEX_NONE && ForeArmIndex != INDEX_NONE))
	{
		return false;
	}

	FAnimGenOfflineTargetPoseData SourceInput;
	SourceInput.BoneNames.Reserve(SourceSkeleton.GetNum());
	SourceInput.PoseKeyframes.SetNum(1);
	FAnimGenOfflineTargetPoseKeyframe& SourceKey = SourceInput.PoseKeyframes[0];
	SourceKey.BonePositions.Reserve(SourceSkeleton.GetNum());
	SourceKey.BoneRotations.Reserve(SourceSkeleton.GetNum());
	const FQuat LowerBackLean(FVector::XAxisVector, FMath::DegreesToRadians(8.0));
	const FQuat RibCageLean(FVector::XAxisVector, FMath::DegreesToRadians(-12.0));
	const FQuat UpperArmSwing(FVector::YAxisVector, FMath::DegreesToRadians(40.0));
	const FQuat ForeArmBend(FVector::ZAxisVector, FMath::DegreesToRadians(70.0));
	TArray<FTransform> SourcePose;
	SourcePose.SetNum(SourceSkeleton.GetNum());
	for (int32 BoneIndex = 0; BoneIndex < SourceSkeleton.GetNum(); ++BoneIndex)
	{
		const int32 ParentIndex = SourceSkeleton.GetParentIndex(BoneIndex);
		const FTransform& LocalTransform = SourceSkeleton.GetRefBonePose()[BoneIndex];
		SourcePose[BoneIndex] = ParentIndex == INDEX_NONE ? LocalTransform : LocalTransform * SourcePose[ParentIndex];
		const FQuat* Rotation = BoneIndex == LowerBackIndex ? &LowerBackLean : BoneIndex == RibCageIndex ? &RibCageLean
			: BoneIndex == UpperArmIndex ? &UpperArmSwing : BoneIndex == ForeArmIndex ? &ForeArmBend : nullptr;
		if (Rotation)
		{
			SourcePose[BoneIndex].SetRotation(*Rotation * SourcePose[BoneIndex].GetRotation());
		}
		SourceInput.BoneNames.Add(SourceSkeleton.GetBoneName(BoneIndex));
		SourceKey.BonePositions.Add(FVector3f(SourcePose[BoneIndex].GetLocation()));
		SourceKey.BoneRotations.Add(FQuat4f(SourcePose[BoneIndex].GetRotation()));
	}

	FAnimGenOfflineTargetPoseData CharacterPose;
	FAnimGenOfflineTargetPoseData SourceConstraint;
	FAnimGenOfflineTargetPoseData RoundTripPose;
	if (!TestTrue(TEXT("SOMA pose retargets onto the character"), RetargetTargetPoseData(*Pair->ForwardRetargeter, SourceInput, CharacterPose)) ||
		!TestTrue(TEXT("Character pose retargets onto SOMA"), RetargetTargetPoseData(*Pair->ReverseRetargeter, CharacterPose, SourceConstraint)) ||
		!TestTrue(TEXT("SOMA constraint retargets back onto the character"), RetargetTargetPoseData(*Pair->ForwardRetargeter, SourceConstraint, RoundTripPose)) ||
		!TestEqual(TEXT("One character pose"), CharacterPose.PoseKeyframes.Num(), 1) ||
		!TestEqual(TEXT("One round trip pose"), RoundTripPose.PoseKeyframes.Num(), 1))
	{
		return false;
	}

	constexpr double MaxRoundTripShift = 0.6;
	const FAnimGenOfflineTargetPoseKeyframe& CharacterKey = CharacterPose.PoseKeyframes[0];
	const FAnimGenOfflineTargetPoseKeyframe& RoundTripKey = RoundTripPose.PoseKeyframes[0];
	const int32 PelvisIndex = CharacterPose.BoneNames.IndexOfByKey(FName("pelvis"));
	const int32 RoundTripPelvisIndex = RoundTripPose.BoneNames.IndexOfByKey(FName("pelvis"));
	if (!TestTrue(TEXT("Pelvis exists"), PelvisIndex != INDEX_NONE && RoundTripPelvisIndex != INDEX_NONE))
	{
		return false;
	}
	const FName CheckedBones[] = {FName("hand_r"), FName("hand_l"), FName("neck_01"), FName("head")};
	for (const FName& BoneName : CheckedBones)
	{
		const int32 BoneIndex = CharacterPose.BoneNames.IndexOfByKey(BoneName);
		const int32 RoundTripIndex = RoundTripPose.BoneNames.IndexOfByKey(BoneName);
		if (!TestTrue(*FString::Printf(TEXT("%s exists"), *BoneName.ToString()), BoneIndex != INDEX_NONE && RoundTripIndex != INDEX_NONE))
		{
			return false;
		}
		const FVector Offset = FVector(CharacterKey.BonePositions[BoneIndex] - CharacterKey.BonePositions[PelvisIndex]);
		const FVector RoundTripOffset = FVector(RoundTripKey.BonePositions[RoundTripIndex] - RoundTripKey.BonePositions[RoundTripPelvisIndex]);
		const double Shift = FVector::Dist(Offset, RoundTripOffset);
		TestTrue(*FString::Printf(TEXT("%s returns to its place (%.3f cm off)"), *BoneName.ToString(), Shift), Shift < MaxRoundTripShift);
	}
	return true;
}

#endif

