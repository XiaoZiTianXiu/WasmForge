// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineRetargetBoneDirectionOp.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineRetargetPose.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "AnimationRuntime.h"
#include "Containers/Array.h"
#include "Engine/SkeletalMesh.h"
#include "Math/Quat.h"
#include "Misc/AutomationTest.h"
#include "Misc/Optional.h"
#include "Retargeter/IKRetargetChainMapping.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Retargeter/IKRetargetProfile.h"
#include "Retargeter/RetargetOps/FKChainsOp.h"
#include "Retargeter/RetargetOps/PinBoneOp.h"
#include "Retargeter/RetargetOps/RunIKRigOp.h"
#include "RetargetEditor/IKRetargeterController.h"
#include "ReferenceSkeleton.h"
#include "Rig/IKRigDefinition.h"
#include "RigEditor/IKRigController.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Tuple.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

// 1. Build a Manny to UEFN automatic retarget pair and verify both directions use the shared generation retarget pose.
// 2. Give the clavicle chains distinct names, map them explicitly, and seed test bone and head rotation offsets.
// 3. Align single bone chains and verify the pelvis remains unchanged.
// 4. Mapped aligns the child and descendant directions. Excluded, UnmappedChild, and ambiguous Branch retain the seed offset.
// 5. Repeat alignment and verify the resulting rotation does not accumulate another offset.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineSingleBonePoseTest,
	"Animation.AnimGenOffline.Core.Retarget.SingleBonePose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FAnimGenOfflineSingleBonePoseTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("Mapped"), TEXT("Excluded"), TEXT("UnmappedChild"), TEXT("Branch")};
	Commands = Names;
}

bool FAnimGenOfflineSingleBonePoseTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TStrongObjectPtr<USkeletalMesh> GenerationMesh(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::MannyMesh));
	TStrongObjectPtr<USkeletalMesh> CharacterMesh(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::UEFNMannequinMesh));
	if (!TestNotNull(TEXT("Generation mesh"), GenerationMesh.Get()) ||
		!TestNotNull(TEXT("Character mesh"), CharacterMesh.Get()))
	{
		return false;
	}

	FAnimGenOfflineRetargetCache Cache;
	const FAnimGenOfflineRetargetPair* Pair = Cache.GetOrBuild(GenerationMesh.Get(), CharacterMesh.Get(), {});
	if (Pair == nullptr)
	{
		AddError(TEXT("Automatic pair builds"));
		return false;
	}
	if (!TestTrue(TEXT("Automatic pair builds"), Pair->bIsValid))
	{
		return false;
	}

	const UIKRetargeterController* Controller = UIKRetargeterController::GetController(Pair->ReverseRetargeter);
	const UIKRetargeterController* ForwardController = UIKRetargeterController::GetController(Pair->ForwardRetargeter);
	if (!Controller || !ForwardController || !Pair->ReverseRetargeter || !Pair->GenerationIKRig || !Pair->CharacterIKRig)
	{
		AddError(TEXT("Automatic pair has its rigs, retargeters and controllers"));
		return false;
	}
	for (const FName BoneName : Pair->GenerationIKRig->GetSkeleton().BoneNames)
	{
		TestTrue(TEXT("Both directions share the generation retarget pose"),
			Controller->GetRotationOffsetForRetargetPoseBone(BoneName, ERetargetSourceOrTarget::Target).Equals(
				ForwardController->GetRotationOffsetForRetargetPoseBone(BoneName, ERetargetSourceOrTarget::Source), 1.e-6));
	}

	const UIKRigController* SourceRigController = UIKRigController::GetController(Pair->CharacterIKRig);
	const UIKRigController* TargetRigController = UIKRigController::GetController(Pair->GenerationIKRig);
	if (!SourceRigController || !TargetRigController)
	{
		AddError(TEXT("IK Rig controllers are available"));
		return false;
	}
	SourceRigController->RenameRetargetChain(FName("LeftClavicle"), FName("SourceConnector"));
	TargetRigController->RenameRetargetChain(FName("LeftClavicle"), FName("TargetConnector"));
	FName TestBone("clavicle_l");
	if (Parameters == TEXT("Branch"))
	{
		TestBone = FName("spine_05");
		SourceRigController->AddRetargetChain(FName("Junction"), TestBone, TestBone, NAME_None);
		TargetRigController->AddRetargetChain(FName("Junction"), TestBone, TestBone, NAME_None);
	}

	FIKRetargetFKChainsOp* FKChainsOp = Controller->GetFirstRetargetOpOfType<FIKRetargetFKChainsOp>();
	if (!TestNotNull(TEXT("FK chain mapping"), FKChainsOp) || !FKChainsOp)
	{
		return false;
	}
	FKChainsOp->Settings.ChainMapping.ReinitializeWithIKRigs(Pair->CharacterIKRig, Pair->GenerationIKRig);
	FKChainsOp->Settings.ChainMapping.AutoMapChains(EAutoMapChainType::Exact, true);
	FKChainsOp->Settings.ChainMapping.SetChainMapping(FName("TargetConnector"), FName("SourceConnector"));
	if (Parameters == TEXT("UnmappedChild"))
	{
		FKChainsOp->Settings.ChainMapping.SetChainMapping(FName("LeftArm"), NAME_None);
	}

	const FQuat SeedOffset(FVector(1.0, 2.0, 3.0).GetSafeNormal(), 0.5);
	Controller->SetRotationOffsetForRetargetPoseBone(TestBone, SeedOffset, ERetargetSourceOrTarget::Target);
	Controller->SetRotationOffsetForRetargetPoseBone(FName("head"), SeedOffset, ERetargetSourceOrTarget::Target);
	const FQuat PelvisOffset = Controller->GetRotationOffsetForRetargetPoseBone(FName("pelvis"), ERetargetSourceOrTarget::Target);
	TArray<FName> ExcludedBones;
	if (Parameters == TEXT("Excluded"))
	{
		ExcludedBones.Add(TestBone);
	}
	AlignSingleBoneRetargetChains(*Pair->ReverseRetargeter, *Controller, ExcludedBones);

	TestTrue(TEXT("Leaf chain retains its authored rotation offset"),
		Controller->GetRotationOffsetForRetargetPoseBone(FName("head"), ERetargetSourceOrTarget::Target).Equals(SeedOffset, 1.e-6));
	TestTrue(TEXT("Pelvis alignment is preserved"),
		Controller->GetRotationOffsetForRetargetPoseBone(FName("pelvis"), ERetargetSourceOrTarget::Target).Equals(PelvisOffset, 1.e-6));

	if (Parameters != TEXT("Mapped"))
	{
		TestTrue(TEXT("A chain without an allowed unambiguous direction keeps its offset"),
			Controller->GetRotationOffsetForRetargetPoseBone(TestBone, ERetargetSourceOrTarget::Target).Equals(SeedOffset, 1.e-6));
		return true;
	}

	FRetargetProfile Profile;
	Profile.FillProfileWithAssetSettings(Pair->ReverseRetargeter);
	FRetargetInitParameters Init;
	Init.SourceSkeletalMesh = CharacterMesh.Get();
	Init.TargetSkeletalMesh = GenerationMesh.Get();
	Init.RetargeterAsset = Pair->ReverseRetargeter;
	Init.CustomProfile = &Profile;
	Init.bSuppressWarnings = true;
	FIKRetargetProcessor Processor;
	Processor.Initialize(Init);
	if (!TestTrue(TEXT("Aligned processor initializes"), Processor.IsInitialized()))
	{
		return false;
	}

	const auto GetDirection = [&Processor](FName StartBone, FName EndBone, ERetargetSourceOrTarget Side)
	{
		return (Processor.GetRetargetPoseBoneTransform(EndBone, Side, ERetargetBoneSpace::Global).GetLocation() -
			Processor.GetRetargetPoseBoneTransform(StartBone, Side, ERetargetBoneSpace::Global).GetLocation()).GetSafeNormal();
	};
	TestTrue(TEXT("Differently named mapped single chains align their child direction"),
		GetDirection(TestBone, FName("upperarm_l"), ERetargetSourceOrTarget::Source).Equals(
			GetDirection(TestBone, FName("upperarm_l"), ERetargetSourceOrTarget::Target), 1.e-4));
	TestTrue(TEXT("Arm descendants retain their chain alignment"),
		GetDirection(FName("upperarm_l"), FName("lowerarm_l"), ERetargetSourceOrTarget::Source).Equals(
			GetDirection(FName("upperarm_l"), FName("lowerarm_l"), ERetargetSourceOrTarget::Target), 1.e-3));

	const FQuat AlignedOffset = Controller->GetRotationOffsetForRetargetPoseBone(TestBone, ERetargetSourceOrTarget::Target);
	AlignSingleBoneRetargetChains(*Pair->ReverseRetargeter, *Controller, {});
	TestTrue(TEXT("Repeated alignment does not accumulate shoulder rotation"),
		Controller->GetRotationOffsetForRetargetPoseBone(TestBone, ERetargetSourceOrTarget::Target).Equals(AlignedOffset, 1.e-5));
	return true;
}

// 1. Build three Manny to UEFN automatic retarget pairs from the same Spine chain patch, which differ only in its options: one keeps the reference pose, one aligns to the character, and one keeps the reference pose and pairs bones one to one.
// 2. Verify the three pairs are distinct, because the pose alignment and the bone mapping of a patch are part of a pair's identity.
// 3. Keeping the reference pose, verify the generation pelvis and every spine bone have no rotation offset in the retarget pose of both directions.
// 4. Aligning to the character, verify the pelvis and the lowest spine bone do have a rotation offset, so step 3 measures the option and not the meshes.
// 5. Keeping the reference pose, verify the neck, the upper arm and the thigh still point the way the character's do, so the bones below were aligned again.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineReferencePoseChainTest,
	"Animation.AnimGenOffline.Core.Retarget.ReferencePoseChain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineReferencePoseChainTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TStrongObjectPtr<USkeletalMesh> GenerationMesh(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::MannyMesh));
	TStrongObjectPtr<USkeletalMesh> CharacterMesh(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::UEFNMannequinMesh));
	if (!TestNotNull(TEXT("Generation mesh"), GenerationMesh.Get()) ||
		!TestNotNull(TEXT("Character mesh"), CharacterMesh.Get()))
	{
		return false;
	}

	const FAnimGenOfflineRetargetChainPatch KeptPatch[] = {
		{FName("Spine"), FName("spine_01"), FName("spine_05"), EAnimGenOfflineRetargetPoseAlignment::KeepReferencePose}
	};
	const FAnimGenOfflineRetargetChainPatch AlignedPatch[] = {
		{FName("Spine"), FName("spine_01"), FName("spine_05"), EAnimGenOfflineRetargetPoseAlignment::AlignToCharacter}
	};
	const FAnimGenOfflineRetargetChainPatch PairedPatch[] = {
		{FName("Spine"), FName("spine_01"), FName("spine_05"), EAnimGenOfflineRetargetPoseAlignment::KeepReferencePose,
			EAnimGenOfflineRetargetBoneMapping::OneToOne}
	};
	FAnimGenOfflineRetargetCache Cache;
	const FAnimGenOfflineRetargetPair* KeptPair = Cache.GetOrBuild(GenerationMesh.Get(), CharacterMesh.Get(), KeptPatch);
	const FAnimGenOfflineRetargetPair* AlignedPair = Cache.GetOrBuild(GenerationMesh.Get(), CharacterMesh.Get(), AlignedPatch);
	const FAnimGenOfflineRetargetPair* PairedPair = Cache.GetOrBuild(GenerationMesh.Get(), CharacterMesh.Get(), PairedPatch);
	if (KeptPair == nullptr || AlignedPair == nullptr || PairedPair == nullptr)
	{
		AddError(TEXT("Automatic pairs build"));
		return false;
	}
	if (!TestTrue(TEXT("Automatic pairs are valid"), KeptPair->bIsValid && AlignedPair->bIsValid && PairedPair->bIsValid) ||
		!TestTrue(TEXT("Pose alignment is part of the pair identity"), KeptPair != AlignedPair) ||
		!TestTrue(TEXT("Bone mapping is part of the pair identity"), KeptPair != PairedPair && AlignedPair != PairedPair))
	{
		return false;
	}

	const UIKRetargeterController* KeptReverseController = UIKRetargeterController::GetController(KeptPair->ReverseRetargeter);
	const UIKRetargeterController* KeptForwardController = UIKRetargeterController::GetController(KeptPair->ForwardRetargeter);
	const UIKRetargeterController* AlignedReverseController = UIKRetargeterController::GetController(AlignedPair->ReverseRetargeter);
	if (!TestNotNull(TEXT("Kept reverse controller"), KeptReverseController) ||
		!TestNotNull(TEXT("Kept forward controller"), KeptForwardController) ||
		!TestNotNull(TEXT("Aligned reverse controller"), AlignedReverseController) ||
		!KeptReverseController || !KeptForwardController || !AlignedReverseController)
	{
		return false;
	}

	const FName TorsoBones[] = {FName("pelvis"), FName("spine_01"), FName("spine_02"), FName("spine_03"), FName("spine_04"), FName("spine_05")};
	for (const FName& BoneName : TorsoBones)
	{
		TestTrue(*FString::Printf(TEXT("%s keeps its reference pose in the reverse retargeter"), *BoneName.ToString()),
			KeptReverseController->GetRotationOffsetForRetargetPoseBone(BoneName, ERetargetSourceOrTarget::Target).IsIdentity(1.e-6));
		TestTrue(*FString::Printf(TEXT("%s keeps its reference pose in the forward retargeter"), *BoneName.ToString()),
			KeptForwardController->GetRotationOffsetForRetargetPoseBone(BoneName, ERetargetSourceOrTarget::Source).IsIdentity(1.e-6));
	}
	const double AlignedSpineDegrees = FMath::RadiansToDegrees(AlignedReverseController->GetRotationOffsetForRetargetPoseBone(
		FName("spine_01"), ERetargetSourceOrTarget::Target).AngularDistance(FQuat::Identity));
	TestTrue(*FString::Printf(TEXT("A spine that aligns to the character is rotated (%.3f degrees)"), AlignedSpineDegrees),
		AlignedSpineDegrees > 5.0);
	const double AlignedPelvisDegrees = FMath::RadiansToDegrees(AlignedReverseController->GetRotationOffsetForRetargetPoseBone(
		FName("pelvis"), ERetargetSourceOrTarget::Target).AngularDistance(FQuat::Identity));
	TestTrue(*FString::Printf(TEXT("The pelvis below a spine that aligns to the character is rotated (%.3f degrees)"), AlignedPelvisDegrees),
		AlignedPelvisDegrees > 1.0);

	FRetargetProfile Profile;
	Profile.FillProfileWithAssetSettings(KeptPair->ReverseRetargeter);
	FRetargetInitParameters Init;
	Init.SourceSkeletalMesh = CharacterMesh.Get();
	Init.TargetSkeletalMesh = GenerationMesh.Get();
	Init.RetargeterAsset = KeptPair->ReverseRetargeter;
	Init.CustomProfile = &Profile;
	Init.bSuppressWarnings = true;
	FIKRetargetProcessor Processor;
	Processor.Initialize(Init);
	if (!TestTrue(TEXT("Processor initializes"), Processor.IsInitialized()))
	{
		return false;
	}

	const auto GetDirection = [&Processor](FName StartBone, FName EndBone, ERetargetSourceOrTarget Side)
	{
		return (Processor.GetRetargetPoseBoneTransform(EndBone, Side, ERetargetBoneSpace::Global).GetLocation() -
			Processor.GetRetargetPoseBoneTransform(StartBone, Side, ERetargetBoneSpace::Global).GetLocation()).GetSafeNormal();
	};
	TestTrue(TEXT("Neck is aligned again below the spine that kept its reference pose"),
		GetDirection(FName("neck_01"), FName("neck_02"), ERetargetSourceOrTarget::Source).Equals(
			GetDirection(FName("neck_01"), FName("neck_02"), ERetargetSourceOrTarget::Target), 1.e-3));
	TestTrue(TEXT("Arms are aligned again below the spine that kept its reference pose"),
		GetDirection(FName("upperarm_l"), FName("lowerarm_l"), ERetargetSourceOrTarget::Source).Equals(
			GetDirection(FName("upperarm_l"), FName("lowerarm_l"), ERetargetSourceOrTarget::Target), 1.e-3));
	TestTrue(TEXT("Legs are aligned again below the pelvis that kept its reference pose"),
		GetDirection(FName("thigh_l"), FName("calf_l"), ERetargetSourceOrTarget::Source).Equals(
			GetDirection(FName("thigh_l"), FName("calf_l"), ERetargetSourceOrTarget::Target), 1.e-3));
	return true;
}

// 1. Build a UE4 mannequin to Manny automatic retarget pair whose patches keep the three bone Spine chain at its reference pose and pair it one to one from its start, pair the LeftArm bones one to one, and align the left clavicle by elevation only. Expect the warning that the retargeters onto Manny leave Manny's metacarpal bones at the retarget pose, because the UE4 mannequin has no metacarpal bones to drive them.
// 2. Verify the Spine and LeftArm chains use one to one rotation in both directions, while the unpatched Neck and RightArm chains stay interpolated.
// 3. Verify the retargeter onto the generation skeleton pins its last spine bone to Manny's last spine bone, because Manny's spine has more bones, in a pin bone op that runs right after the FK chains op. Verify it pins nothing for the arm, which has as many bones, and that the retargeter from the generation skeleton pins nothing.
// 4. Build a Manny to UE4 mannequin pair with the same kind of Spine patch and verify its Spine chain stays interpolated and unpinned, because the character spine has fewer bones.
// 5. Build a UE4 mannequin to Manny pair whose Spine patch pairs one to one without the from start rule and verify its Spine chain stays interpolated and unpinned, because the bone counts differ.
// 6. Bend Manny's two upper spine bones by 10 degrees each, retarget that pose onto the UE4 mannequin, and compare it with the retargeted reference pose. Verify the last generation spine bone, the neck and the head turned by the 20 degrees Manny's last spine bone turned, and the spine bone below did not turn.
// 7. Verify the left clavicle of the generation retarget pose took over the slope of the character's clavicle, which differs from its reference slope.
// 8. Verify that clavicle kept the heading of its own reference pose and was not turned to the character's heading. The Spine patch keeps the bones above the clavicle at their reference pose, so that heading is the one of the reference skeleton.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineChainPatchOptionsTest,
	"Animation.AnimGenOffline.Core.Retarget.ChainPatchOptions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineChainPatchOptionsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TStrongObjectPtr<USkeletalMesh> ShortSpineMesh(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::UE4MannequinMesh));
	TStrongObjectPtr<USkeletalMesh> LongSpineMesh(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::MannyMesh));
	if (!TestNotNull(TEXT("Short spine mesh"), ShortSpineMesh.Get()) ||
		!TestNotNull(TEXT("Long spine mesh"), LongSpineMesh.Get()) || !ShortSpineMesh || !LongSpineMesh)
	{
		return false;
	}

	const FAnimGenOfflineRetargetChainPatch ShortSpinePatches[] = {
		{FName("Spine"), FName("spine_01"), FName("spine_03"), EAnimGenOfflineRetargetPoseAlignment::KeepReferencePose,
			EAnimGenOfflineRetargetBoneMapping::OneToOneFromStart},
		{FName("LeftClavicle"), FName("clavicle_l"), FName("clavicle_l"), EAnimGenOfflineRetargetPoseAlignment::AlignElevationToCharacter},
		{FName("LeftArm"), FName("upperarm_l"), FName("hand_l"), EAnimGenOfflineRetargetPoseAlignment::AlignToCharacter,
			EAnimGenOfflineRetargetBoneMapping::OneToOne}
	};
	const FAnimGenOfflineRetargetChainPatch LongSpinePatches[] = {
		{FName("Spine"), FName("spine_01"), FName("spine_05"), EAnimGenOfflineRetargetPoseAlignment::KeepReferencePose,
			EAnimGenOfflineRetargetBoneMapping::OneToOneFromStart}
	};
	const FAnimGenOfflineRetargetChainPatch PlainOneToOnePatches[] = {
		{FName("Spine"), FName("spine_01"), FName("spine_03"), EAnimGenOfflineRetargetPoseAlignment::KeepReferencePose,
			EAnimGenOfflineRetargetBoneMapping::OneToOne}
	};
	// The UE4 mannequin has no metacarpal bones, so the retargeters onto Manny leave Manny's metacarpals at the retarget pose.
	AddExpectedMessagePlain(TEXT("at the retarget pose even though mapped chains drive bones below them: index_metacarpal_l"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 0);
	FAnimGenOfflineRetargetCache Cache;
	const FAnimGenOfflineRetargetPair* Pair = Cache.GetOrBuild(ShortSpineMesh.Get(), LongSpineMesh.Get(), ShortSpinePatches);
	const FAnimGenOfflineRetargetPair* FewerBonesPair = Cache.GetOrBuild(LongSpineMesh.Get(), ShortSpineMesh.Get(), LongSpinePatches);
	const FAnimGenOfflineRetargetPair* PlainOneToOnePair = Cache.GetOrBuild(ShortSpineMesh.Get(), LongSpineMesh.Get(), PlainOneToOnePatches);
	if (Pair == nullptr || FewerBonesPair == nullptr || PlainOneToOnePair == nullptr)
	{
		AddError(TEXT("Automatic pairs build"));
		return false;
	}
	if (!TestTrue(TEXT("Automatic pairs are valid"), Pair->bIsValid && FewerBonesPair->bIsValid && PlainOneToOnePair->bIsValid) ||
		!Pair->ReverseRetargeter || !Pair->ForwardRetargeter)
	{
		return false;
	}

	const UIKRetargeterController* ReverseController = UIKRetargeterController::GetController(Pair->ReverseRetargeter);
	const UIKRetargeterController* ForwardController = UIKRetargeterController::GetController(Pair->ForwardRetargeter);
	const UIKRetargeterController* FewerBonesReverseController = UIKRetargeterController::GetController(FewerBonesPair->ReverseRetargeter);
	const UIKRetargeterController* FewerBonesForwardController = UIKRetargeterController::GetController(FewerBonesPair->ForwardRetargeter);
	const UIKRetargeterController* PlainOneToOneReverseController = UIKRetargeterController::GetController(PlainOneToOnePair->ReverseRetargeter);
	const UIKRetargeterController* PlainOneToOneForwardController = UIKRetargeterController::GetController(PlainOneToOnePair->ForwardRetargeter);
	if (!TestNotNull(TEXT("Reverse controller"), ReverseController) || !TestNotNull(TEXT("Forward controller"), ForwardController) ||
		!TestNotNull(TEXT("Fewer bones reverse controller"), FewerBonesReverseController) ||
		!TestNotNull(TEXT("Fewer bones forward controller"), FewerBonesForwardController) ||
		!TestNotNull(TEXT("Plain one to one reverse controller"), PlainOneToOneReverseController) ||
		!TestNotNull(TEXT("Plain one to one forward controller"), PlainOneToOneForwardController) ||
		!ReverseController || !ForwardController || !FewerBonesReverseController || !FewerBonesForwardController ||
		!PlainOneToOneReverseController || !PlainOneToOneForwardController)
	{
		return false;
	}

	// Reports the rotation mode of a target chain, which is unset while the op has no settings for that chain.
	const auto GetRotationMode = [](const UIKRetargeterController& Controller, FName TargetChainName)
	{
		TOptional<EFKChainRotationMode> RotationMode;
		const FIKRetargetFKChainsOp* FKChainsOp = Controller.GetFirstRetargetOpOfType<FIKRetargetFKChainsOp>();
		if (!FKChainsOp)
		{
			return RotationMode;
		}
		for (const FRetargetFKChainSettings& ChainSettings : FKChainsOp->Settings.ChainsToRetarget)
		{
			if (ChainSettings.TargetChainName == TargetChainName)
			{
				RotationMode = ChainSettings.RotationMode;
				break;
			}
		}
		return RotationMode;
	};
	const TOptional<EFKChainRotationMode> OneToOne(EFKChainRotationMode::OneToOne);
	const TOptional<EFKChainRotationMode> Interpolated(EFKChainRotationMode::Interpolated);
	TestTrue(TEXT("Spine pairs one to one from the generation skeleton"), GetRotationMode(*ForwardController, FName("Spine")) == OneToOne);
	TestTrue(TEXT("Spine pairs one to one onto the generation skeleton"), GetRotationMode(*ReverseController, FName("Spine")) == OneToOne);
	TestTrue(TEXT("An arm with as many bones pairs one to one from the generation skeleton"), GetRotationMode(*ForwardController, FName("LeftArm")) == OneToOne);
	TestTrue(TEXT("An arm with as many bones pairs one to one onto the generation skeleton"), GetRotationMode(*ReverseController, FName("LeftArm")) == OneToOne);
	TestTrue(TEXT("An unpatched arm stays interpolated from the generation skeleton"), GetRotationMode(*ForwardController, FName("RightArm")) == Interpolated);
	TestTrue(TEXT("An unpatched arm stays interpolated onto the generation skeleton"), GetRotationMode(*ReverseController, FName("RightArm")) == Interpolated);
	TestTrue(TEXT("Neck stays interpolated from the generation skeleton"), GetRotationMode(*ForwardController, FName("Neck")) == Interpolated);
	TestTrue(TEXT("Neck stays interpolated onto the generation skeleton"), GetRotationMode(*ReverseController, FName("Neck")) == Interpolated);
	TestTrue(TEXT("A character spine with fewer bones stays interpolated from the generation skeleton"),
		GetRotationMode(*FewerBonesForwardController, FName("Spine")) == Interpolated);
	TestTrue(TEXT("A character spine with fewer bones stays interpolated onto the generation skeleton"),
		GetRotationMode(*FewerBonesReverseController, FName("Spine")) == Interpolated);
	TestTrue(TEXT("A spine with another bone count stays interpolated from the generation skeleton without the from start rule"),
		GetRotationMode(*PlainOneToOneForwardController, FName("Spine")) == Interpolated);
	TestTrue(TEXT("A spine with another bone count stays interpolated onto the generation skeleton without the from start rule"),
		GetRotationMode(*PlainOneToOneReverseController, FName("Spine")) == Interpolated);

	// Counts the bones a retargeter pins to the source skeleton by rotation, with their reference offset kept and their
	// children carried along. A bone name of None matches any bone.
	const auto CountChainEndPins = [](UIKRetargeter* Retargeter, FName CharacterBoneName, FName GenerationBoneName)
	{
		int32 NumPins = 0;
		if (!Retargeter)
		{
			return NumPins;
		}
		for (const FIKRetargetPinBoneOp* PinBoneOp : Retargeter->GetAllRetargetOpsOfType<FIKRetargetPinBoneOp>())
		{
			if (!PinBoneOp || PinBoneOp->Settings.SkeletonToCopyFrom != ERetargetSourceOrTarget::Source ||
				PinBoneOp->Settings.RotationMode != EPinBoneRotationMode::MaintainOffsetFromBoneToCopyFrom ||
				PinBoneOp->Settings.bCopyTranslation || !PinBoneOp->Settings.bCopyRotation || !PinBoneOp->Settings.bPropagateToChildren)
			{
				continue;
			}
			for (const FPinBoneData& PinBoneData : PinBoneOp->Settings.BonesToPin)
			{
				if ((CharacterBoneName.IsNone() || PinBoneData.BoneToCopyFrom.BoneName == CharacterBoneName) &&
					(GenerationBoneName.IsNone() || PinBoneData.BoneToCopyTo.BoneName == GenerationBoneName))
				{
					++NumPins;
				}
			}
		}
		return NumPins;
	};
	TestEqual(TEXT("The last generation spine bone is pinned to the last character spine bone"),
		CountChainEndPins(Pair->ReverseRetargeter, FName("spine_05"), FName("spine_03")), 1);
	TestEqual(TEXT("Only the spine is pinned onto the generation skeleton"), CountChainEndPins(Pair->ReverseRetargeter, NAME_None, NAME_None), 1);
	TestEqual(TEXT("Nothing is pinned from the generation skeleton"), CountChainEndPins(Pair->ForwardRetargeter, NAME_None, NAME_None), 0);
	TestEqual(TEXT("A character spine with fewer bones is not pinned"), CountChainEndPins(FewerBonesPair->ReverseRetargeter, NAME_None, NAME_None), 0);
	TestEqual(TEXT("A spine without the from start rule is not pinned"), CountChainEndPins(PlainOneToOnePair->ReverseRetargeter, NAME_None, NAME_None), 0);

	const TArray<FInstancedStruct>& ReverseOps = Pair->ReverseRetargeter->GetRetargetOps();
	const int32 FKChainsOpIndex = ReverseOps.IndexOfByPredicate([](const FInstancedStruct& OpStruct)
	{
		return OpStruct.GetPtr<FIKRetargetFKChainsOp>() != nullptr;
	});
	const int32 ChainEndPinOpIndex = ReverseOps.IndexOfByPredicate([](const FInstancedStruct& OpStruct)
	{
		const FIKRetargetPinBoneOp* PinBoneOp = OpStruct.GetPtr<FIKRetargetPinBoneOp>();
		return PinBoneOp && PinBoneOp->Settings.SkeletonToCopyFrom == ERetargetSourceOrTarget::Source;
	});
	TestTrue(TEXT("The chain end pin runs right after the FK chains op"),
		FKChainsOpIndex != INDEX_NONE && ChainEndPinOpIndex == FKChainsOpIndex + 1);

	// Poses the character from its reference pose with its two upper spine bones each bent by the given rotation.
	const FReferenceSkeleton& CharacterSkeleton = LongSpineMesh->GetRefSkeleton();
	const int32 UpperSpineIndex = CharacterSkeleton.FindBoneIndex(FName("spine_04"));
	const int32 LastSpineIndex = CharacterSkeleton.FindBoneIndex(FName("spine_05"));
	if (!TestTrue(TEXT("Upper spine bones exist"), UpperSpineIndex != INDEX_NONE && LastSpineIndex != INDEX_NONE))
	{
		return false;
	}
	TArray<FTransform> CharacterGlobalPose;
	const auto BuildCharacterPose = [&CharacterSkeleton, &CharacterGlobalPose, UpperSpineIndex, LastSpineIndex](
		const FQuat& Bend, FAnimGenOfflineTargetPoseData& OutPose)
	{
		const int32 NumBones = CharacterSkeleton.GetNum();
		CharacterGlobalPose.SetNum(NumBones);
		OutPose.BoneNames.Reset(NumBones);
		OutPose.PoseKeyframes.SetNum(1);
		FAnimGenOfflineTargetPoseKeyframe& Keyframe = OutPose.PoseKeyframes[0];
		Keyframe.BonePositions.Reset(NumBones);
		Keyframe.BoneRotations.Reset(NumBones);
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			const int32 ParentIndex = CharacterSkeleton.GetParentIndex(BoneIndex);
			const FTransform& LocalTransform = CharacterSkeleton.GetRefBonePose()[BoneIndex];
			CharacterGlobalPose[BoneIndex] = ParentIndex == INDEX_NONE ? LocalTransform : LocalTransform * CharacterGlobalPose[ParentIndex];
			if (BoneIndex == UpperSpineIndex || BoneIndex == LastSpineIndex)
			{
				CharacterGlobalPose[BoneIndex].SetRotation(Bend * CharacterGlobalPose[BoneIndex].GetRotation());
			}
			OutPose.BoneNames.Add(CharacterSkeleton.GetBoneName(BoneIndex));
			Keyframe.BonePositions.Add(FVector3f(CharacterGlobalPose[BoneIndex].GetLocation()));
			Keyframe.BoneRotations.Add(FQuat4f(CharacterGlobalPose[BoneIndex].GetRotation()));
		}
	};
	constexpr double BendDegrees = 10.0;
	FAnimGenOfflineTargetPoseData CharacterReferencePose;
	FAnimGenOfflineTargetPoseData CharacterBentPose;
	BuildCharacterPose(FQuat::Identity, CharacterReferencePose);
	BuildCharacterPose(FQuat(FVector::XAxisVector, FMath::DegreesToRadians(BendDegrees)), CharacterBentPose);

	FAnimGenOfflineTargetPoseData GenerationReferencePose;
	FAnimGenOfflineTargetPoseData GenerationBentPose;
	if (!TestTrue(TEXT("Character reference pose retargets onto the generation skeleton"),
			RetargetTargetPoseData(*Pair->ReverseRetargeter, CharacterReferencePose, GenerationReferencePose)) ||
		!TestTrue(TEXT("Bent character pose retargets onto the generation skeleton"),
			RetargetTargetPoseData(*Pair->ReverseRetargeter, CharacterBentPose, GenerationBentPose)) ||
		!TestEqual(TEXT("One generation reference pose"), GenerationReferencePose.PoseKeyframes.Num(), 1) ||
		!TestEqual(TEXT("One generation bent pose"), GenerationBentPose.PoseKeyframes.Num(), 1))
	{
		return false;
	}

	// The bones above the two bent bones turn by both bends, the bone below them does not turn.
	constexpr double MaxTurnErrorDegrees = 1.0;
	const TPair<FName, double> ExpectedTurns[] = {
		{FName("spine_02"), 0.0}, {FName("spine_03"), 2.0 * BendDegrees}, {FName("neck_01"), 2.0 * BendDegrees}, {FName("head"), 2.0 * BendDegrees}};
	for (const TPair<FName, double>& ExpectedTurn : ExpectedTurns)
	{
		const int32 ReferenceIndex = GenerationReferencePose.BoneNames.IndexOfByKey(ExpectedTurn.Key);
		const int32 BentIndex = GenerationBentPose.BoneNames.IndexOfByKey(ExpectedTurn.Key);
		if (!TestTrue(*FString::Printf(TEXT("%s exists on the generation skeleton"), *ExpectedTurn.Key.ToString()),
			ReferenceIndex != INDEX_NONE && BentIndex != INDEX_NONE))
		{
			return false;
		}
		const double TurnDegrees = FMath::RadiansToDegrees(FQuat(GenerationBentPose.PoseKeyframes[0].BoneRotations[BentIndex]).AngularDistance(
			FQuat(GenerationReferencePose.PoseKeyframes[0].BoneRotations[ReferenceIndex])));
		TestTrue(*FString::Printf(TEXT("%s turns with the character's upper spine (%.3f degrees, expected %.1f)"),
			*ExpectedTurn.Key.ToString(), TurnDegrees, ExpectedTurn.Value), FMath::Abs(TurnDegrees - ExpectedTurn.Value) < MaxTurnErrorDegrees);
	}

	FRetargetProfile Profile;
	Profile.FillProfileWithAssetSettings(Pair->ReverseRetargeter);
	FRetargetInitParameters Init;
	Init.SourceSkeletalMesh = LongSpineMesh.Get();
	Init.TargetSkeletalMesh = ShortSpineMesh.Get();
	Init.RetargeterAsset = Pair->ReverseRetargeter;
	Init.CustomProfile = &Profile;
	Init.bSuppressWarnings = true;
	FIKRetargetProcessor Processor;
	Processor.Initialize(Init);
	if (!TestTrue(TEXT("Processor initializes"), Processor.IsInitialized()))
	{
		return false;
	}

	const auto GetDirection = [&Processor](FName StartBone, FName EndBone, ERetargetSourceOrTarget Side)
	{
		return (Processor.GetRetargetPoseBoneTransform(EndBone, Side, ERetargetBoneSpace::Global).GetLocation() -
			Processor.GetRetargetPoseBoneTransform(StartBone, Side, ERetargetBoneSpace::Global).GetLocation()).GetSafeNormal();
	};
	const FVector CharacterDirection = GetDirection(FName("clavicle_l"), FName("upperarm_l"), ERetargetSourceOrTarget::Source);
	const FVector GenerationDirection = GetDirection(FName("clavicle_l"), FName("upperarm_l"), ERetargetSourceOrTarget::Target);

	const FReferenceSkeleton& GenerationSkeleton = ShortSpineMesh->GetRefSkeleton();
	const int32 ClavicleIndex = GenerationSkeleton.FindBoneIndex(FName("clavicle_l"));
	const int32 UpperArmIndex = GenerationSkeleton.FindBoneIndex(FName("upperarm_l"));
	if (!TestTrue(TEXT("Clavicle bones exist"), ClavicleIndex != INDEX_NONE && UpperArmIndex != INDEX_NONE))
	{
		return false;
	}
	const FVector ReferenceDirection = (FAnimationRuntime::GetComponentSpaceTransformRefPose(GenerationSkeleton, UpperArmIndex).GetLocation() -
		FAnimationRuntime::GetComponentSpaceTransformRefPose(GenerationSkeleton, ClavicleIndex).GetLocation()).GetSafeNormal();
	const FVector ReferenceHeading = FVector(ReferenceDirection.X, ReferenceDirection.Y, 0.0).GetSafeNormal();
	const FVector GenerationHeading = FVector(GenerationDirection.X, GenerationDirection.Y, 0.0).GetSafeNormal();
	const FVector CharacterHeading = FVector(CharacterDirection.X, CharacterDirection.Y, 0.0).GetSafeNormal();

	TestTrue(*FString::Printf(TEXT("The two clavicles slope differently in their reference poses (character %.4f, generation %.4f)"),
		CharacterDirection.Z, ReferenceDirection.Z), !FMath::IsNearlyEqual(CharacterDirection.Z, ReferenceDirection.Z, 5.e-3));
	TestTrue(*FString::Printf(TEXT("Clavicle takes over the character's slope (character %.4f, generation %.4f)"), CharacterDirection.Z, GenerationDirection.Z),
		FMath::IsNearlyEqual(CharacterDirection.Z, GenerationDirection.Z, 1.e-3));
	TestTrue(*FString::Printf(TEXT("The two clavicles head differently (%.3f degrees apart)"),
		FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(CharacterHeading, ReferenceHeading), -1.0, 1.0)))),
		!CharacterHeading.Equals(ReferenceHeading, 1.e-2));
	TestTrue(TEXT("Clavicle keeps the heading of its reference pose"), GenerationHeading.Equals(ReferenceHeading, 1.e-3));
	return true;
}

// 1. Build a UE4 mannequin to Manny automatic retarget pair whose patches keep the Spine chain at its reference pose and pair it one to one from its start, align the left clavicle by elevation only, and pair the LeftArm bones one to one. Expect the warning that the retargeters onto Manny leave Manny's metacarpal bones at the retarget pose.
// 2. Verify both retargeters hold a Transfer Bone Direction op with exactly the left clavicle pair. On the retargeter from the generation skeleton it runs right after the FK chains op. On the retargeter onto the generation skeleton the chain end pin runs right after the FK chains op and the Transfer Bone Direction op right after that pin. In both it runs ahead of the Run IK Rig op.
// 3. Verify the clavicles of the two skeletons head more than 15 degrees apart in their reference poses, so a roll of one is not a roll of the other.
// 4. Pose the generation skeleton four times from its reference pose: unchanged, with the left clavicle rolled 30 degrees about its own axis, with the left clavicle raised 10 degrees and rolled 30 degrees, and with the left clavicle swung 10 degrees about the up axis. Retarget the four poses onto Manny.
// 5. Verify the roll alone leaves the direction of Manny's left clavicle within 0.5 degrees of the unchanged pose, and rolls that clavicle by the 30 degrees about its own direction in the same sense as the generation clavicle, within 0.5 degrees.
// 6. Verify the raised and rolled pose changed the slope of the generation clavicle by more than 5 degrees, and changes the slope of Manny's left clavicle by that same angle, within 0.5 degrees.
// 7. Verify the swung pose turns the heading of the generation clavicle by more than 5 degrees, turns the heading of Manny's left clavicle by that same signed angle, and keeps the slope of Manny's left clavicle, within 0.5 degrees.
// 8. Retarget the four Manny poses back onto the generation skeleton and verify the left clavicle returns to the rotation it was posed with, within 0.5 degrees.
// 9. Disable the Run IK Rig op of the retargeter onto Manny and add a left upper arm pair to its bone direction op. Retarget the four poses with the upper arm pair listed before the clavicle pair, and again with it listed after. Verify both orders pose Manny's left clavicle and upper arm the same, within 0.1 degrees, then restore the single clavicle pair.
// 10. Disable FK on the Manny chain mapped to LeftArm and retarget the four poses again. Verify Manny's left upper arm keeps the rotation on the corrected clavicle that it has in the unchanged pose, within 0.5 degrees, then enable FK on that chain and the Run IK Rig op again.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineBoneDirectionOpTest,
	"Animation.AnimGenOffline.Core.Retarget.BoneDirectionOp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineBoneDirectionOpTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TStrongObjectPtr<USkeletalMesh> GenerationMesh(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::UE4MannequinMesh));
	TStrongObjectPtr<USkeletalMesh> CharacterMesh(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::MannyMesh));
	if (!TestNotNull(TEXT("Generation mesh"), GenerationMesh.Get()) ||
		!TestNotNull(TEXT("Character mesh"), CharacterMesh.Get()) || !GenerationMesh || !CharacterMesh)
	{
		return false;
	}

	const FAnimGenOfflineRetargetChainPatch ChainPatches[] = {
		{FName("Spine"), FName("spine_01"), FName("spine_03"), EAnimGenOfflineRetargetPoseAlignment::KeepReferencePose,
			EAnimGenOfflineRetargetBoneMapping::OneToOneFromStart},
		{FName("LeftClavicle"), FName("clavicle_l"), FName("clavicle_l"), EAnimGenOfflineRetargetPoseAlignment::AlignElevationToCharacter},
		{FName("LeftArm"), FName("upperarm_l"), FName("hand_l"), EAnimGenOfflineRetargetPoseAlignment::AlignToCharacter,
			EAnimGenOfflineRetargetBoneMapping::OneToOne}
	};
	// The UE4 mannequin has no metacarpal bones, so the retargeters onto Manny leave Manny's metacarpals at the retarget pose.
	AddExpectedMessagePlain(TEXT("at the retarget pose even though mapped chains drive bones below them: index_metacarpal_l"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 0);
	FAnimGenOfflineRetargetCache Cache;
	const FAnimGenOfflineRetargetPair* Pair = Cache.GetOrBuild(GenerationMesh.Get(), CharacterMesh.Get(), ChainPatches);
	if (Pair == nullptr)
	{
		AddError(TEXT("Automatic pair builds"));
		return false;
	}
	if (!TestTrue(TEXT("Automatic pair is valid"), Pair->bIsValid) || !Pair->ForwardRetargeter || !Pair->ReverseRetargeter)
	{
		return false;
	}

	// Where the ops this test looks at sit in the op stack of a retargeter, and the bone pairs of its bone direction op.
	struct FOpOrder
	{
		int32 FKChainsOpIndex = INDEX_NONE;
		int32 ChainEndPinOpIndex = INDEX_NONE;
		int32 BoneDirectionOpIndex = INDEX_NONE;
		int32 RunIKRigOpIndex = INDEX_NONE;
		int32 NumBonePairs = 0;
		FName SourceBone;
		FName TargetBone;
	};
	const auto GetOpOrder = [](const UIKRetargeter& Retargeter)
	{
		FOpOrder OpOrder;
		const TArray<FInstancedStruct>& RetargetOps = Retargeter.GetRetargetOps();
		for (int32 OpIndex = 0; OpIndex < RetargetOps.Num(); ++OpIndex)
		{
			const FInstancedStruct& OpStruct = RetargetOps[OpIndex];
			const FIKRetargetPinBoneOp* PinBoneOp = OpStruct.GetPtr<FIKRetargetPinBoneOp>();
			const FAnimGenOfflineRetargetBoneDirectionOp* BoneDirectionOp = OpStruct.GetPtr<FAnimGenOfflineRetargetBoneDirectionOp>();
			if (OpStruct.GetPtr<FIKRetargetFKChainsOp>())
			{
				OpOrder.FKChainsOpIndex = OpIndex;
			}
			else if (PinBoneOp && PinBoneOp->Settings.SkeletonToCopyFrom == ERetargetSourceOrTarget::Source)
			{
				OpOrder.ChainEndPinOpIndex = OpIndex;
			}
			else if (BoneDirectionOp)
			{
				OpOrder.BoneDirectionOpIndex = OpIndex;
				OpOrder.NumBonePairs = BoneDirectionOp->Settings.BonePairs.Num();
				if (OpOrder.NumBonePairs > 0)
				{
					OpOrder.SourceBone = BoneDirectionOp->Settings.BonePairs[0].SourceBone;
					OpOrder.TargetBone = BoneDirectionOp->Settings.BonePairs[0].TargetBone;
				}
			}
			else if (OpStruct.GetPtr<FIKRetargetRunIKRigOp>())
			{
				OpOrder.RunIKRigOpIndex = OpIndex;
			}
		}
		return OpOrder;
	};
	const FOpOrder ForwardOrder = GetOpOrder(*Pair->ForwardRetargeter);
	const FOpOrder ReverseOrder = GetOpOrder(*Pair->ReverseRetargeter);
	TestTrue(TEXT("The bone direction op from the generation skeleton holds the left clavicle pair"),
		ForwardOrder.NumBonePairs == 1 && ForwardOrder.SourceBone == FName("clavicle_l") && ForwardOrder.TargetBone == FName("clavicle_l"));
	TestTrue(TEXT("The bone direction op onto the generation skeleton holds the left clavicle pair"),
		ReverseOrder.NumBonePairs == 1 && ReverseOrder.SourceBone == FName("clavicle_l") && ReverseOrder.TargetBone == FName("clavicle_l"));
	TestTrue(TEXT("From the generation skeleton the bone direction op runs right after the FK chains op"),
		ForwardOrder.FKChainsOpIndex != INDEX_NONE && ForwardOrder.BoneDirectionOpIndex == ForwardOrder.FKChainsOpIndex + 1);
	TestTrue(TEXT("Onto the generation skeleton the bone direction op runs right after the chain end pin"),
		ReverseOrder.FKChainsOpIndex != INDEX_NONE && ReverseOrder.ChainEndPinOpIndex == ReverseOrder.FKChainsOpIndex + 1 &&
		ReverseOrder.BoneDirectionOpIndex == ReverseOrder.ChainEndPinOpIndex + 1);
	TestTrue(TEXT("The bone direction ops run ahead of the Run IK Rig ops"),
		ForwardOrder.BoneDirectionOpIndex != INDEX_NONE && ForwardOrder.BoneDirectionOpIndex < ForwardOrder.RunIKRigOpIndex &&
		ReverseOrder.BoneDirectionOpIndex != INDEX_NONE && ReverseOrder.BoneDirectionOpIndex < ReverseOrder.RunIKRigOpIndex);

	const FReferenceSkeleton& GenerationSkeleton = GenerationMesh->GetRefSkeleton();
	const FReferenceSkeleton& CharacterSkeleton = CharacterMesh->GetRefSkeleton();
	const int32 ClavicleIndex = GenerationSkeleton.FindBoneIndex(FName("clavicle_l"));
	const int32 UpperArmIndex = GenerationSkeleton.FindBoneIndex(FName("upperarm_l"));
	const int32 CharacterClavicleIndex = CharacterSkeleton.FindBoneIndex(FName("clavicle_l"));
	const int32 CharacterUpperArmIndex = CharacterSkeleton.FindBoneIndex(FName("upperarm_l"));
	if (!TestTrue(TEXT("Clavicle bones exist"), ClavicleIndex != INDEX_NONE && UpperArmIndex != INDEX_NONE &&
		CharacterClavicleIndex != INDEX_NONE && CharacterUpperArmIndex != INDEX_NONE))
	{
		return false;
	}

	const FVector GenerationReferenceDirection = (FAnimationRuntime::GetComponentSpaceTransformRefPose(GenerationSkeleton, UpperArmIndex).GetLocation() -
		FAnimationRuntime::GetComponentSpaceTransformRefPose(GenerationSkeleton, ClavicleIndex).GetLocation()).GetSafeNormal();
	const FVector CharacterReferenceDirection = (FAnimationRuntime::GetComponentSpaceTransformRefPose(CharacterSkeleton, CharacterUpperArmIndex).GetLocation() -
		FAnimationRuntime::GetComponentSpaceTransformRefPose(CharacterSkeleton, CharacterClavicleIndex).GetLocation()).GetSafeNormal();
	const double HeadingDifferenceDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(
		FVector(GenerationReferenceDirection.X, GenerationReferenceDirection.Y, 0.0).GetSafeNormal(),
		FVector(CharacterReferenceDirection.X, CharacterReferenceDirection.Y, 0.0).GetSafeNormal()), -1.0, 1.0)));
	TestTrue(*FString::Printf(TEXT("The two clavicles head more than 15 degrees apart (%.3f degrees)"), HeadingDifferenceDegrees),
		HeadingDifferenceDegrees > 15.0);

	// One keyframe per pose: the reference pose, the clavicle rolled, the clavicle raised and rolled, and the clavicle swung.
	constexpr double RollDegrees = 30.0;
	constexpr double RaiseDegrees = 10.0;
	constexpr double SwingDegrees = 10.0;
	constexpr int32 NumPoses = 4;
	constexpr int32 ReferencePoseIndex = 0;
	constexpr int32 RolledPoseIndex = 1;
	constexpr int32 RaisedPoseIndex = 2;
	constexpr int32 SwungPoseIndex = 3;
	const FVector RaiseAxis = FVector::CrossProduct(GenerationReferenceDirection, FVector::UpVector).GetSafeNormal();
	const FQuat Roll(GenerationReferenceDirection, FMath::DegreesToRadians(RollDegrees));
	const FQuat ClavicleMotions[NumPoses] = {FQuat::Identity, Roll, FQuat(RaiseAxis, FMath::DegreesToRadians(RaiseDegrees)) * Roll,
		FQuat(FVector::UpVector, FMath::DegreesToRadians(SwingDegrees))};

	const int32 NumGenerationBones = GenerationSkeleton.GetNum();
	FAnimGenOfflineTargetPoseData GenerationPoses;
	GenerationPoses.BoneNames.Reserve(NumGenerationBones);
	for (int32 BoneIndex = 0; BoneIndex < NumGenerationBones; ++BoneIndex)
	{
		GenerationPoses.BoneNames.Add(GenerationSkeleton.GetBoneName(BoneIndex));
	}
	GenerationPoses.PoseKeyframes.SetNum(NumPoses);
	TArray<FTransform> GenerationGlobalPose;
	GenerationGlobalPose.SetNum(NumGenerationBones);
	for (int32 PoseIndex = 0; PoseIndex < NumPoses; ++PoseIndex)
	{
		FAnimGenOfflineTargetPoseKeyframe& Keyframe = GenerationPoses.PoseKeyframes[PoseIndex];
		Keyframe.FrameIndex = PoseIndex;
		Keyframe.KeyTick = FFrameNumber(PoseIndex * 800);
		Keyframe.BonePositions.Reserve(NumGenerationBones);
		Keyframe.BoneRotations.Reserve(NumGenerationBones);
		for (int32 BoneIndex = 0; BoneIndex < NumGenerationBones; ++BoneIndex)
		{
			const int32 ParentIndex = GenerationSkeleton.GetParentIndex(BoneIndex);
			const FTransform& LocalTransform = GenerationSkeleton.GetRefBonePose()[BoneIndex];
			GenerationGlobalPose[BoneIndex] = ParentIndex == INDEX_NONE ? LocalTransform : LocalTransform * GenerationGlobalPose[ParentIndex];
			if (BoneIndex == ClavicleIndex)
			{
				GenerationGlobalPose[BoneIndex].SetRotation(ClavicleMotions[PoseIndex] * GenerationGlobalPose[BoneIndex].GetRotation());
			}
			Keyframe.BonePositions.Add(FVector3f(GenerationGlobalPose[BoneIndex].GetLocation()));
			Keyframe.BoneRotations.Add(FQuat4f(GenerationGlobalPose[BoneIndex].GetRotation()));
		}
	}

	FAnimGenOfflineTargetPoseData CharacterPoses;
	FAnimGenOfflineTargetPoseData RoundTripPoses;
	if (!TestTrue(TEXT("Generation poses retarget onto the character"),
			RetargetTargetPoseData(*Pair->ForwardRetargeter, GenerationPoses, CharacterPoses)) ||
		!TestEqual(TEXT("All character poses retained"), CharacterPoses.PoseKeyframes.Num(), NumPoses) ||
		!TestTrue(TEXT("Character poses retarget back onto the generation skeleton"),
			RetargetTargetPoseData(*Pair->ReverseRetargeter, CharacterPoses, RoundTripPoses)) ||
		!TestEqual(TEXT("All round trip poses retained"), RoundTripPoses.PoseKeyframes.Num(), NumPoses))
	{
		return false;
	}

	const int32 OutputClavicleIndex = CharacterPoses.BoneNames.IndexOfByKey(FName("clavicle_l"));
	const int32 OutputUpperArmIndex = CharacterPoses.BoneNames.IndexOfByKey(FName("upperarm_l"));
	const int32 RoundTripClavicleIndex = RoundTripPoses.BoneNames.IndexOfByKey(FName("clavicle_l"));
	if (!TestTrue(TEXT("Clavicle bones exist in the retargeted poses"),
		OutputClavicleIndex != INDEX_NONE && OutputUpperArmIndex != INDEX_NONE && RoundTripClavicleIndex != INDEX_NONE))
	{
		return false;
	}

	constexpr double MaxErrorDegrees = 0.5;
	const auto GetClavicleDirection = [](const FAnimGenOfflineTargetPoseKeyframe& Keyframe, int32 ClavicleBoneIndex, int32 UpperArmBoneIndex)
	{
		return FVector(Keyframe.BonePositions[UpperArmBoneIndex] - Keyframe.BonePositions[ClavicleBoneIndex]).GetSafeNormal();
	};
	const auto GetSlopeDegrees = [](const FVector& Direction)
	{
		return FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Direction.Z, -1.0, 1.0)));
	};
	const auto GetHeadingDegrees = [](const FVector& Direction)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X));
	};
	const FVector CharacterDirection = GetClavicleDirection(CharacterPoses.PoseKeyframes[ReferencePoseIndex], OutputClavicleIndex, OutputUpperArmIndex);
	const FVector CharacterRolledDirection = GetClavicleDirection(CharacterPoses.PoseKeyframes[RolledPoseIndex], OutputClavicleIndex, OutputUpperArmIndex);
	const FVector CharacterRaisedDirection = GetClavicleDirection(CharacterPoses.PoseKeyframes[RaisedPoseIndex], OutputClavicleIndex, OutputUpperArmIndex);
	const FVector CharacterSwungDirection = GetClavicleDirection(CharacterPoses.PoseKeyframes[SwungPoseIndex], OutputClavicleIndex, OutputUpperArmIndex);

	const double RollSwingDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(CharacterDirection, CharacterRolledDirection), -1.0, 1.0)));
	TestTrue(*FString::Printf(TEXT("A roll of the generation clavicle does not swing the character clavicle (%.3f degrees)"), RollSwingDegrees),
		RollSwingDegrees < MaxErrorDegrees);
	// The generation clavicle rolls by a positive angle about its own direction, so the character clavicle must turn the same way about its own.
	const FQuat CharacterRollDelta = FQuat(CharacterPoses.PoseKeyframes[RolledPoseIndex].BoneRotations[OutputClavicleIndex]) *
		FQuat(CharacterPoses.PoseKeyframes[ReferencePoseIndex].BoneRotations[OutputClavicleIndex]).Inverse();
	const double CharacterRollDegrees = FMath::RadiansToDegrees(CharacterRollDelta.GetNormalized().GetTwistAngle(CharacterDirection));
	TestTrue(*FString::Printf(TEXT("The character clavicle rolls like the generation clavicle (%.3f degrees, expected %.1f)"), CharacterRollDegrees, RollDegrees),
		FMath::Abs(CharacterRollDegrees - RollDegrees) < MaxErrorDegrees);

	const double GenerationSlopeChange = GetSlopeDegrees(GetClavicleDirection(GenerationPoses.PoseKeyframes[RaisedPoseIndex], ClavicleIndex, UpperArmIndex)) -
		GetSlopeDegrees(GetClavicleDirection(GenerationPoses.PoseKeyframes[ReferencePoseIndex], ClavicleIndex, UpperArmIndex));
	const double CharacterSlopeChange = GetSlopeDegrees(CharacterRaisedDirection) - GetSlopeDegrees(CharacterDirection);
	TestTrue(*FString::Printf(TEXT("The generation clavicle was raised by the test (%.3f degrees)"), GenerationSlopeChange),
		FMath::Abs(GenerationSlopeChange) > 0.5 * RaiseDegrees);
	TestTrue(*FString::Printf(TEXT("The character clavicle slope changes like the generation clavicle slope (%.3f degrees, generation %.3f)"),
		CharacterSlopeChange, GenerationSlopeChange), FMath::Abs(CharacterSlopeChange - GenerationSlopeChange) < MaxErrorDegrees);

	const FVector GenerationDirection = GetClavicleDirection(GenerationPoses.PoseKeyframes[ReferencePoseIndex], ClavicleIndex, UpperArmIndex);
	const FVector GenerationSwungDirection = GetClavicleDirection(GenerationPoses.PoseKeyframes[SwungPoseIndex], ClavicleIndex, UpperArmIndex);
	const double GenerationHeadingChange = FMath::FindDeltaAngleDegrees(GetHeadingDegrees(GenerationDirection), GetHeadingDegrees(GenerationSwungDirection));
	const double CharacterHeadingChange = FMath::FindDeltaAngleDegrees(GetHeadingDegrees(CharacterDirection), GetHeadingDegrees(CharacterSwungDirection));
	const double CharacterSwungSlopeChange = GetSlopeDegrees(CharacterSwungDirection) - GetSlopeDegrees(CharacterDirection);
	TestTrue(*FString::Printf(TEXT("The generation clavicle was swung by the test (%.3f degrees)"), GenerationHeadingChange),
		FMath::Abs(GenerationHeadingChange) > 0.5 * SwingDegrees);
	TestTrue(*FString::Printf(TEXT("The character clavicle heading changes like the generation clavicle heading (%.3f degrees, generation %.3f)"),
		CharacterHeadingChange, GenerationHeadingChange), FMath::Abs(CharacterHeadingChange - GenerationHeadingChange) < MaxErrorDegrees);
	TestTrue(*FString::Printf(TEXT("A swing of the generation clavicle keeps the character clavicle slope (%.3f degrees)"), CharacterSwungSlopeChange),
		FMath::Abs(CharacterSwungSlopeChange) < MaxErrorDegrees);

	for (int32 PoseIndex = 0; PoseIndex < NumPoses; ++PoseIndex)
	{
		const double RoundTripErrorDegrees = FMath::RadiansToDegrees(FQuat(RoundTripPoses.PoseKeyframes[PoseIndex].BoneRotations[RoundTripClavicleIndex]).AngularDistance(
			FQuat(GenerationPoses.PoseKeyframes[PoseIndex].BoneRotations[ClavicleIndex])));
		TestTrue(*FString::Printf(TEXT("Pose %d returns the generation clavicle to its rotation (%.3f degrees off)"), PoseIndex, RoundTripErrorDegrees),
			RoundTripErrorDegrees < MaxErrorDegrees);
	}

	const UIKRetargeterController* ForwardController = UIKRetargeterController::GetController(Pair->ForwardRetargeter);
	if (!TestNotNull(TEXT("Forward retargeter controller"), ForwardController) || !ForwardController)
	{
		return false;
	}
	FAnimGenOfflineRetargetBoneDirectionOp* ForwardDirectionOp = ForwardController->GetFirstRetargetOpOfType<FAnimGenOfflineRetargetBoneDirectionOp>();
	FIKRetargetFKChainsOp* ForwardFKChainsOp = ForwardController->GetFirstRetargetOpOfType<FIKRetargetFKChainsOp>();
	FIKRetargetRunIKRigOp* ForwardRunIKRigOp = ForwardController->GetFirstRetargetOpOfType<FIKRetargetRunIKRigOp>();
	if (!TestNotNull(TEXT("Forward bone direction op"), ForwardDirectionOp) || !TestNotNull(TEXT("Forward FK chains op"), ForwardFKChainsOp) ||
		!TestNotNull(TEXT("Forward Run IK Rig op"), ForwardRunIKRigOp) || !ForwardDirectionOp || !ForwardFKChainsOp || !ForwardRunIKRigOp)
	{
		return false;
	}

	// The IK goals would pose the arm again after the bone direction op, so only the ops before them are measured.
	ForwardRunIKRigOp->SetEnabled(false);
	const TArray<FAnimGenOfflineRetargetBoneDirectionPair> OriginalBonePairs = ForwardDirectionOp->Settings.BonePairs;
	if (!TestEqual(TEXT("The forward bone direction op holds one pair"), OriginalBonePairs.Num(), 1) || OriginalBonePairs.Num() != 1)
	{
		return false;
	}
	FAnimGenOfflineRetargetBoneDirectionPair UpperArmPair;
	UpperArmPair.SourceBone = FName("upperarm_l");
	UpperArmPair.SourceChildBone = FName("lowerarm_l");
	UpperArmPair.TargetBone = FName("upperarm_l");
	UpperArmPair.TargetChildBone = FName("lowerarm_l");

	FAnimGenOfflineTargetPoseData ChildFirstPoses;
	FAnimGenOfflineTargetPoseData ParentFirstPoses;
	ForwardDirectionOp->Settings.BonePairs = {UpperArmPair, OriginalBonePairs[0]};
	const bool bChildFirstRetargeted = RetargetTargetPoseData(*Pair->ForwardRetargeter, GenerationPoses, ChildFirstPoses);
	ForwardDirectionOp->Settings.BonePairs = {OriginalBonePairs[0], UpperArmPair};
	const bool bParentFirstRetargeted = RetargetTargetPoseData(*Pair->ForwardRetargeter, GenerationPoses, ParentFirstPoses);
	ForwardDirectionOp->Settings.BonePairs = OriginalBonePairs;
	if (!TestTrue(TEXT("Both pair orders retarget"), bChildFirstRetargeted && bParentFirstRetargeted) ||
		!TestEqual(TEXT("All child first poses retained"), ChildFirstPoses.PoseKeyframes.Num(), NumPoses) ||
		!TestEqual(TEXT("All parent first poses retained"), ParentFirstPoses.PoseKeyframes.Num(), NumPoses) ||
		ChildFirstPoses.BoneNames != ParentFirstPoses.BoneNames)
	{
		return false;
	}

	// Successive runs of the same retargeter already differ by a few hundredths of a degree on some bones.
	constexpr double MaxOrderErrorDegrees = 0.1;
	for (int32 PoseIndex = 0; PoseIndex < NumPoses; ++PoseIndex)
	{
		const FAnimGenOfflineTargetPoseKeyframe& ChildFirstKeyframe = ChildFirstPoses.PoseKeyframes[PoseIndex];
		const FAnimGenOfflineTargetPoseKeyframe& ParentFirstKeyframe = ParentFirstPoses.PoseKeyframes[PoseIndex];
		const double ClavicleOrderErrorDegrees = FMath::RadiansToDegrees(FQuat(ChildFirstKeyframe.BoneRotations[OutputClavicleIndex]).AngularDistance(
			FQuat(ParentFirstKeyframe.BoneRotations[OutputClavicleIndex])));
		const double UpperArmOrderErrorDegrees = FMath::RadiansToDegrees(FQuat(ChildFirstKeyframe.BoneRotations[OutputUpperArmIndex]).AngularDistance(
			FQuat(ParentFirstKeyframe.BoneRotations[OutputUpperArmIndex])));
		TestTrue(*FString::Printf(TEXT("Pose %d poses the clavicle and upper arm the same in both pair orders (%.4f and %.4f degrees apart)"),
			PoseIndex, ClavicleOrderErrorDegrees, UpperArmOrderErrorDegrees),
			ClavicleOrderErrorDegrees < MaxOrderErrorDegrees && UpperArmOrderErrorDegrees < MaxOrderErrorDegrees);
	}

	const FName CharacterArmChainName = ForwardFKChainsOp->Settings.ChainMapping.GetChainMappedTo(FName("LeftArm"), ERetargetSourceOrTarget::Source);
	FRetargetFKChainSettings* CharacterArmChainSettings = ForwardFKChainsOp->Settings.ChainsToRetarget.FindByPredicate(
		[CharacterArmChainName](const FRetargetFKChainSettings& ChainSettings)
		{
			return ChainSettings.TargetChainName == CharacterArmChainName;
		});
	if (!TestNotNull(TEXT("Character arm chain settings"), CharacterArmChainSettings) || !CharacterArmChainSettings)
	{
		return false;
	}

	CharacterArmChainSettings->EnableFK = false;
	FAnimGenOfflineTargetPoseData ArmFKDisabledPoses;
	const bool bArmFKDisabledRetargeted = RetargetTargetPoseData(*Pair->ForwardRetargeter, GenerationPoses, ArmFKDisabledPoses);
	CharacterArmChainSettings->EnableFK = true;
	ForwardRunIKRigOp->SetEnabled(true);
	if (!TestTrue(TEXT("Poses retarget with the arm chain FK disabled"), bArmFKDisabledRetargeted) ||
		!TestEqual(TEXT("All arm FK disabled poses retained"), ArmFKDisabledPoses.PoseKeyframes.Num(), NumPoses) ||
		ArmFKDisabledPoses.BoneNames != CharacterPoses.BoneNames)
	{
		return false;
	}

	const auto GetUpperArmLocalRotation = [OutputClavicleIndex, OutputUpperArmIndex](const FAnimGenOfflineTargetPoseKeyframe& Keyframe)
	{
		return FQuat(Keyframe.BoneRotations[OutputClavicleIndex]).Inverse() * FQuat(Keyframe.BoneRotations[OutputUpperArmIndex]);
	};
	const FQuat ReferenceUpperArmLocalRotation = GetUpperArmLocalRotation(ArmFKDisabledPoses.PoseKeyframes[ReferencePoseIndex]);
	for (int32 PoseIndex = 0; PoseIndex < NumPoses; ++PoseIndex)
	{
		const double LocalErrorDegrees = FMath::RadiansToDegrees(GetUpperArmLocalRotation(ArmFKDisabledPoses.PoseKeyframes[PoseIndex]).AngularDistance(
			ReferenceUpperArmLocalRotation));
		TestTrue(*FString::Printf(TEXT("Pose %d keeps the upper arm with FK disabled on the corrected clavicle (%.3f degrees off)"), PoseIndex, LocalErrorDegrees),
			LocalErrorDegrees < MaxErrorDegrees);
	}
	return true;
}

#endif

