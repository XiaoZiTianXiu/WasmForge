// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Animation/AnimBlueprint.h"
#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetData.h"
#include "UObject/StrongObjectPtr.h"

#include "RetargetEditor/IKRetargetBatchOperation.h"
#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/RetargetOps/FKChainsOp.h"
#include "Retargeter/RetargetOps/PinBoneOp.h"
#include "Rig/IKRigDefinition.h"
#include "RigEditor/IKRigController.h"

#include "IKRigScriptingTestUtils.h"

// These tests cover scripting calls that used to overwrite or discard data without saying so: a bone that was
// cleared for a typo, an offset that was added to instead of set, a pose that was reset by a call that could not
// align it, and a batch that handed back animations it never retargeted. The calls that refuse now also raise a
// script error, which the tests read back with CaptureScriptErrors.
// Each one builds its assets in memory, so nothing is written to the project.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigSetRetargetRootUnknownBoneTest, "Animation.IKRig.Scripting.SetRetargetRoot.UnknownBoneKeepsTheExistingBone", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigSetRetargetRootUnknownBoneTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	FTestCharacter Character;
	UIKRigController* Controller = Character.RigController;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	TestTrue(TEXT("The fixture starts with Pelvis as the retarget root"), Controller->GetRetargetRoot() == FName(TEXT("Pelvis")));
	TestTrue(TEXT("The fixture starts with Root as the root motion bone"), Controller->GetRootMotionBone() == FName(TEXT("Root")));

	bool bResult = true;
	auto SetRetargetRoot = [&](const FName BoneName)
	{
		return CaptureScriptErrors([&]() { bResult = Controller->SetRetargetRoot(BoneName); });
	};
	auto SetRootMotionBone = [&](const FName BoneName)
	{
		return CaptureScriptErrors([&]() { bResult = Controller->SetRootMotionBone(BoneName); });
	};

	// a bone the skeleton does not have is refused with a script error, and the existing bones stay put (they used to be cleared while the call returned true)
	FString Raised = SetRetargetRoot(TEXT("NoSuchBone"));
	TestFalse(TEXT("SetRetargetRoot refuses an unknown bone"), bResult);
	TestTrue(TEXT("SetRetargetRoot raises a script error for an unknown bone"), Raised.Contains(TEXT("SetRetargetRoot")) && Raised.Contains(TEXT("NoSuchBone")));
	TestTrue(TEXT("The retarget root is unchanged"), Controller->GetRetargetRoot() == FName(TEXT("Pelvis")));
	Raised = SetRootMotionBone(TEXT("NoSuchBone"));
	TestFalse(TEXT("SetRootMotionBone refuses an unknown bone"), bResult);
	TestTrue(TEXT("SetRootMotionBone raises a script error for an unknown bone"), Raised.Contains(TEXT("SetRootMotionBone")) && Raised.Contains(TEXT("NoSuchBone")));
	TestTrue(TEXT("The root motion bone is unchanged"), Controller->GetRootMotionBone() == FName(TEXT("Root")));

	// a real bone is accepted, without a script error
	Raised = SetRetargetRoot(TEXT("Spine"));
	TestTrue(TEXT("SetRetargetRoot accepts a real bone"), bResult);
	TestRaisedNothing(*this, TEXT("A real retarget root raises nothing"), Raised);
	TestTrue(TEXT("The retarget root changed"), Controller->GetRetargetRoot() == FName(TEXT("Spine")));
	Raised = SetRootMotionBone(TEXT("Pelvis"));
	TestTrue(TEXT("SetRootMotionBone accepts a real bone"), bResult);
	TestRaisedNothing(*this, TEXT("A real root motion bone raises nothing"), Raised);
	TestTrue(TEXT("The root motion bone changed"), Controller->GetRootMotionBone() == FName(TEXT("Pelvis")));

	// None is the way to clear them on purpose
	Raised = SetRetargetRoot(NAME_None);
	TestTrue(TEXT("SetRetargetRoot accepts None"), bResult);
	TestRaisedNothing(*this, TEXT("Clearing the retarget root raises nothing"), Raised);
	TestTrue(TEXT("None clears the retarget root"), Controller->GetRetargetRoot() == NAME_None);
	Raised = SetRootMotionBone(NAME_None);
	TestTrue(TEXT("SetRootMotionBone accepts None"), bResult);
	TestRaisedNothing(*this, TEXT("Clearing the root motion bone raises nothing"), Raised);
	TestTrue(TEXT("None clears the root motion bone"), Controller->GetRootMotionBone() == NAME_None);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigSetRootOffsetTest, "Animation.IKRig.Scripting.RetargetPose.SetRootOffsetSetsInsteadOfAdding", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigSetRootOffsetTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;

	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	const ERetargetSourceOrTarget Side = ERetargetSourceOrTarget::Target;

	// each call replaces the offset (it used to add to it, so calling it twice doubled the move)
	Fixture.Controller->SetRootOffsetInRetargetPose(FVector(0.0, 0.0, 10.0), Side);
	TestEqual(TEXT("First set"), Fixture.Controller->GetRootOffsetInRetargetPose(Side).Z, 10.0);
	Fixture.Controller->SetRootOffsetInRetargetPose(FVector(0.0, 0.0, 20.0), Side);
	TestEqual(TEXT("Second set replaces the first"), Fixture.Controller->GetRootOffsetInRetargetPose(Side).Z, 20.0);

	// the retarget pose only allows a vertical root offset, so X and Y are dropped and Z is whatever was asked for
	Fixture.Controller->SetRootOffsetInRetargetPose(FVector(5.0, 5.0, 0.0), Side);
	TestTrue(TEXT("Only the vertical component is kept, and it is zero"), Fixture.Controller->GetRootOffsetInRetargetPose(Side).Equals(FVector::ZeroVector));

	// the other side of the retargeter is untouched
	TestTrue(TEXT("The source pose was not changed"), Fixture.Controller->GetRootOffsetInRetargetPose(ERetargetSourceOrTarget::Source).Equals(FVector::ZeroVector));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigSnapToGroundTest, "Animation.IKRig.Scripting.RetargetPose.SnapToGroundStillRestoresTheHeight", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigSnapToGroundTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;

	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	const ERetargetSourceOrTarget Side = ERetargetSourceOrTarget::Target;

	// lift the pelvis 10 units: the foot is now 10 above where it stands in the reference pose
	Fixture.Controller->SetRootOffsetInRetargetPose(FVector(0.0, 0.0, 10.0), Side);
	TestEqual(TEXT("The pelvis is raised"), Fixture.Controller->GetRootOffsetInRetargetPose(Side).Z, 10.0);

	// snapping the foot back to the ground works out a delta of -10 and adds it to the offset, which puts the offset back to zero
	Fixture.Controller->SnapBoneToGround(TEXT("Foot"), Side);
	TestTrue(TEXT("Snapping the foot to the ground undoes the lift"), FMath::IsNearlyZero(Fixture.Controller->GetRootOffsetInRetargetPose(Side).Z, 0.001));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigAutoAlignAllBonesTest, "Animation.IKRig.Scripting.RetargetPose.AutoAlignAllBonesKeepsThePoseWhenItCannotAlign", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigAutoAlignAllBonesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	const FQuat BoneOffset(FVector::UpVector, 0.5);
	const ERetargetSourceOrTarget Side = ERetargetSourceOrTarget::Target;

	// a retargeter with no IK Rigs or meshes cannot align anything, so the pose it already has must survive the call, and the script is told
	{
		TStrongObjectPtr<UIKRetargeter> Retargeter(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
		UIKRetargeterController* Controller = UIKRetargeterController::GetController(Retargeter.Get());
		if (!TestNotNull(TEXT("Retargeter controller"), Controller))
		{
			return false;
		}

		Controller->SetRotationOffsetForRetargetPoseBone(TEXT("Spine"), BoneOffset, Side);
		const FString Raised = CaptureScriptErrors([&]() { Controller->AutoAlignAllBones(Side); });
		TestTrue(TEXT("The bone offset survives when there is nothing to align with"), Controller->GetRotationOffsetForRetargetPoseBone(TEXT("Spine"), Side).Equals(BoneOffset));
		TestTrue(TEXT("Aligning with nothing to align with raises a script error"), Raised.Contains(TEXT("AutoAlignAllBones")));
	}

	// with meshes and IK Rigs but no mapped chains it initializes, but there is still no bone it could align
	{
		FTestRetargeter Fixture;
		if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
		{
			return false;
		}

		Fixture.Controller->SetRotationOffsetForRetargetPoseBone(TEXT("Spine"), BoneOffset, Side);
		const FString Raised = CaptureScriptErrors([&]() { Fixture.Controller->AutoAlignAllBones(Side); });
		TestTrue(TEXT("The bone offset survives when no chains are mapped"), Fixture.Controller->GetRotationOffsetForRetargetPoseBone(TEXT("Spine"), Side).Equals(BoneOffset));
		TestTrue(TEXT("Aligning with no mapped chains raises a script error"), Raised.Contains(TEXT("AutoAlignAllBones")));
	}

	// clearing the source IK Rig keeps the source preview mesh, so the retargeter still initializes, but nothing is mapped any more
	{
		FAlignableRetargeter Fixture;
		if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
		{
			return false;
		}

		Fixture.Controller->SetIKRig(ERetargetSourceOrTarget::Source, nullptr);
		Fixture.Controller->SetRotationOffsetForRetargetPoseBone(TEXT("Spine"), BoneOffset, Side);
		const FString Raised = CaptureScriptErrors([&]() { Fixture.Controller->AutoAlignAllBones(Side); });
		TestTrue(TEXT("The bone offset survives when the source IK Rig is cleared"), Fixture.Controller->GetRotationOffsetForRetargetPoseBone(TEXT("Spine"), Side).Equals(BoneOffset));
		TestTrue(TEXT("Aligning with the source IK Rig cleared raises a script error"), Raised.Contains(TEXT("AutoAlignAllBones")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigAutoAlignAllBonesFromResetPoseTest, "Animation.IKRig.Scripting.RetargetPose.AutoAlignAllBonesStartsFromTheResetPose", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigAutoAlignAllBonesFromResetPoseTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	const ERetargetSourceOrTarget Side = ERetargetSourceOrTarget::Target;
	const TArray<FName> AlignedBones = { TEXT("Pelvis"), TEXT("Spine"), TEXT("Thigh") };

	FAlignableRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// the characters are the same, so aligning everything must undo a spine rotation however the pose got there,
	// and the rotation the reset removes must not leak into the bones aligned first (aligning a second time used to fix them)
	Fixture.Controller->SetRotationOffsetForRetargetPoseBone(TEXT("Spine"), FQuat(FVector::YAxisVector, 0.5), Side);
	for (int32 Pass = 1; Pass <= 2; ++Pass)
	{
		const FString Raised = CaptureScriptErrors([&]() { Fixture.Controller->AutoAlignAllBones(Side); });
		TestRaisedNothing(*this, TEXT("Aligning raises nothing when the retargeter can align"), Raised);
		for (const FName Bone : AlignedBones)
		{
			const FQuat Offset = Fixture.Controller->GetRotationOffsetForRetargetPoseBone(Bone, Side);
			TestTrue(FString::Printf(TEXT("Pass %d leaves %s with no rotation offset (it has %s)"), Pass, *Bone.ToString(), *Offset.ToString()), Offset.Equals(FQuat::Identity, 1.e-4f));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigResetRetargetPoseVersionTest, "Animation.IKRig.Scripting.RetargetPose.ResetRetargetPoseChangesThePoseVersion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigResetRetargetPoseVersionTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	const ERetargetSourceOrTarget Side = ERetargetSourceOrTarget::Target;
	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// anything that has loaded the pose (an auto align, a retargeter preview) only reloads it when its version changes
	const FName PoseName = Fixture.Controller->GetCurrentRetargetPoseName(Side);
	Fixture.Controller->SetRotationOffsetForRetargetPoseBone(TEXT("Spine"), FQuat(FVector::YAxisVector, 0.5), Side);
	const int32 VersionBeforeReset = Fixture.Controller->GetCurrentRetargetPose(Side).GetVersion();
	Fixture.Controller->ResetRetargetPose(PoseName, TArray<FName>(), Side);
	TestNotEqual(TEXT("Resetting the whole pose changes its version"), Fixture.Controller->GetCurrentRetargetPose(Side).GetVersion(), VersionBeforeReset);

	Fixture.Controller->SetRotationOffsetForRetargetPoseBone(TEXT("Spine"), FQuat(FVector::YAxisVector, 0.5), Side);
	const int32 VersionBeforeBoneReset = Fixture.Controller->GetCurrentRetargetPose(Side).GetVersion();
	Fixture.Controller->ResetRetargetPose(PoseName, { TEXT("Spine") }, Side);
	TestNotEqual(TEXT("Resetting some bones changes the pose version"), Fixture.Controller->GetCurrentRetargetPose(Side).GetVersion(), VersionBeforeBoneReset);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetRefusalTest, "Animation.IKRig.Scripting.BatchRetarget.RefusesWhenThereIsNothingToRetargetWith", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetRefusalTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	// if the batch does duplicate assets they land in this mount, never in the project
	FScopedTestMount Mount;

	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// a set of two animations, so a refusal is a refusal of the whole set
	TStrongObjectPtr<UAnimSequence> SequenceA(MakeSequence(Fixture.Source.Skeleton.Get()));
	TStrongObjectPtr<UAnimSequence> SequenceB(MakeSequence(Fixture.Source.Skeleton.Get()));

	FIKRetargetBatchOperationInputs Inputs;
	Inputs.AssetsToRetarget.Add(FAssetData(SequenceA.Get()));
	Inputs.AssetsToRetarget.Add(FAssetData(SequenceB.Get()));
	Inputs.SourceMesh = Fixture.Source.Mesh.Get();
	Inputs.TargetMesh = Fixture.Target.Mesh.Get();
	Inputs.IKRetargetAsset = Fixture.Retargeter.Get();
	Inputs.TargetPath = TEXT("/IKRigScriptingTests");
	Inputs.bIncludeReferencedAssets = false;

	int32 NumResults = -1;
	auto RunBatch = [&]()
	{
		return CaptureScriptErrors([&]() { NumResults = UIKRetargetBatchOperation::RunBatchRetarget(Inputs).Num(); });
	};

	// no ops: the batch used to duplicate the animations and return them as static reference poses, and now says why it will not run
	FString Raised = RunBatch();
	TestEqual(TEXT("A retargeter with no ops returns nothing"), NumResults, 0);
	TestTrue(TEXT("A retargeter with no ops raises a script error"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("no enabled ops")));

	// ops that are all disabled are the same
	const int32 PinOpIndex = Fixture.Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct());
	TestEqual(TEXT("A pin bone op was added"), PinOpIndex, 0);
	Fixture.Controller->SetRetargetOpEnabled(PinOpIndex, false);
	Raised = RunBatch();
	TestEqual(TEXT("A retargeter with only disabled ops returns nothing"), NumResults, 0);
	TestTrue(TEXT("A retargeter with only disabled ops raises a script error"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("no enabled ops")));

	// From here on the set holds no animation (a skeleton is not one), so a run that is not refused stops before it duplicates anything.
	// Whatever the answer, the test cannot write assets, and the message says which check stopped the run.
	Inputs.AssetsToRetarget.Reset();
	Inputs.AssetsToRetarget.Add(FAssetData(Fixture.Source.Skeleton.Get()));

	// an enabled op that retargets chains has nothing to work with when the IK Rigs have no chains to map, so it never runs
	TestTrue(TEXT("An FK chains op was added"), Fixture.Controller->AddRetargetOp(FIKRetargetFKChainsOp::StaticStruct()) != INDEX_NONE);
	Raised = RunBatch();
	TestEqual(TEXT("A retargeter whose only enabled op cannot run returns nothing"), NumResults, 0);
	TestTrue(TEXT("A retargeter whose only enabled op cannot run raises a script error"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("none of its enabled ops can run")));

	// and it cannot run without IK Rigs at all
	Fixture.Controller->SetIKRig(ERetargetSourceOrTarget::Source, nullptr);
	Fixture.Controller->SetIKRig(ERetargetSourceOrTarget::Target, nullptr);
	Raised = RunBatch();
	TestEqual(TEXT("A retargeter with no IK Rigs and an op that needs them returns nothing"), NumResults, 0);
	TestTrue(TEXT("A retargeter with no IK Rigs and an op that needs them raises a script error"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("none of its enabled ops can run")));

	// a run that aborts before it duplicates anything must not hand back the original animations as its results, and has no retargeter to blame
	Inputs.IKRetargetAsset = nullptr;
	Raised = RunBatch();
	TestEqual(TEXT("A run with no retargeter returns nothing"), NumResults, 0);
	TestTrue(TEXT("A run with no retargeter raises a script error"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("No animations were retargeted")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetEmptyResultTest, "Animation.IKRig.Scripting.BatchRetarget.RaisesWhenNothingWasRetargeted", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetEmptyResultTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// a retargeter that can retarget: both IK Rigs and an enabled op
	TestEqual(TEXT("A pin bone op was added"), Fixture.Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct()), 0);

	// but the set holds no animation (a skeleton is not one), so the run produces nothing
	FIKRetargetBatchOperationInputs Inputs;
	Inputs.AssetsToRetarget.Add(FAssetData(Fixture.Source.Skeleton.Get()));
	Inputs.SourceMesh = Fixture.Source.Mesh.Get();
	Inputs.TargetMesh = Fixture.Target.Mesh.Get();
	Inputs.IKRetargetAsset = Fixture.Retargeter.Get();
	Inputs.bIncludeReferencedAssets = false;

	int32 NumResults = -1;
	const FString Raised = CaptureScriptErrors([&]() { NumResults = UIKRetargetBatchOperation::RunBatchRetarget(Inputs).Num(); });
	TestEqual(TEXT("A set with no animation returns nothing"), NumResults, 0);
	TestTrue(TEXT("An empty result raises a script error instead of looking like a run with nothing to do"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("No animations were retargeted")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetWithoutIKRigsTest, "Animation.IKRig.Scripting.BatchRetarget.IsNotRefusedWithoutIKRigsWhenAnOpDoesNotNeedOne", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetWithoutIKRigsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// no IK Rigs at all, but a pin bone op, which is always ready to run (it matches bones by name, not through an IK Rig)
	Fixture.Controller->SetIKRig(ERetargetSourceOrTarget::Source, nullptr);
	Fixture.Controller->SetIKRig(ERetargetSourceOrTarget::Target, nullptr);
	TestEqual(TEXT("A pin bone op was added"), Fixture.Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct()), 0);

	// the set holds no animation (a skeleton is not one), so the run stops before it duplicates anything and the test cannot write assets,
	// and what matters is which check stops it
	FIKRetargetBatchOperationInputs Inputs;
	Inputs.AssetsToRetarget.Add(FAssetData(Fixture.Source.Skeleton.Get()));
	Inputs.SourceMesh = Fixture.Source.Mesh.Get();
	Inputs.TargetMesh = Fixture.Target.Mesh.Get();
	Inputs.IKRetargetAsset = Fixture.Retargeter.Get();
	Inputs.bIncludeReferencedAssets = false;

	int32 NumResults = -1;
	const FString Raised = CaptureScriptErrors([&]() { NumResults = UIKRetargetBatchOperation::RunBatchRetarget(Inputs).Num(); });
	TestEqual(TEXT("A set with no animation returns nothing"), NumResults, 0);
	TestFalse(TEXT("An op that does not need an IK Rig keeps the retargeter from being refused"), Raised.Contains(TEXT("cannot retarget anything")));
	TestTrue(TEXT("The run only stops because the set has no animation"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("No animations were retargeted")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetAnimBlueprintTest, "Animation.IKRig.Scripting.BatchRetarget.AnimBlueprintsDoNotNeedARetargeterThatCanRun", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetAnimBlueprintTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	// if the batch does duplicate assets they land in this mount, never in the project
	FScopedTestMount Mount;

	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// a retargeter that cannot run, since it has no ops, and no target IK Rig to take a mesh from
	Fixture.Controller->SetIKRig(ERetargetSourceOrTarget::Target, nullptr);

	// an Animation Blueprint only needs its skeleton swapped (it has to be compiled, or the batch skips it)
	TStrongObjectPtr<UAnimBlueprint> Blueprint(MakeAnimBlueprint(Fixture.Source.Skeleton.Get()));
	if (!TestNotNull(TEXT("A compiled Animation Blueprint"), Blueprint.Get()) || !TestNotNull(TEXT("It has a generated class"), Blueprint->GetAnimBlueprintGeneratedClass()))
	{
		return false;
	}
	TStrongObjectPtr<UAnimSequence> Sequence(MakeSequence(Fixture.Source.Skeleton.Get()));

	// with no target mesh a run that is not refused stops before it duplicates anything, so the test cannot write assets,
	// and what matters is which check stops it
	FIKRetargetBatchOperationInputs Inputs;
	Inputs.AssetsToRetarget.Add(FAssetData(Blueprint.Get()));
	Inputs.SourceMesh = Fixture.Source.Mesh.Get();
	Inputs.IKRetargetAsset = Fixture.Retargeter.Get();
	Inputs.TargetPath = TEXT("/IKRigScriptingTests");

	int32 NumResults = -1;
	auto RunBatch = [&]()
	{
		return CaptureScriptErrors([&]() { NumResults = UIKRetargetBatchOperation::RunBatchRetarget(Inputs).Num(); });
	};

	FString Raised = RunBatch();
	TestEqual(TEXT("A batch of Animation Blueprints returns no animations"), NumResults, 0);
	TestFalse(TEXT("A retargeter that cannot run does not keep Animation Blueprints from being retargeted"), Raised.Contains(TEXT("cannot retarget anything")));
	TestTrue(TEXT("The run only stops because it has no target mesh"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("No animations were retargeted")));

	// a sequence in the same batch does go through the retargeter's ops, so the whole batch is refused
	Inputs.AssetsToRetarget.Add(FAssetData(Sequence.Get()));
	Raised = RunBatch();
	TestEqual(TEXT("A batch with a sequence and a retargeter that cannot run returns nothing"), NumResults, 0);
	TestTrue(TEXT("A batch with a sequence and a retargeter that cannot run is refused"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("no enabled ops")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetOverrideSetTest, "Animation.IKRig.Scripting.BatchRetarget.OverrideSetsThatCanEnableAnOpAreNotRefused", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetOverrideSetTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// a pin bone op that is disabled in the asset, and an override set that enables it (an override keeps the value the op has when it is
	// added, so the op is on for that moment)
	const int32 OpIndex = Fixture.Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct());
	TestEqual(TEXT("A pin bone op was added"), OpIndex, 0);
	const FName OpName = Fixture.Controller->GetOpName(OpIndex);
	const FName EnablingSet = Fixture.Controller->AddNewRetargetOverrideSet(TEXT("EnableThePinBoneOp"));
	TestTrue(TEXT("The bEnabled override was added"), Fixture.Controller->AddPropertyOverrideToOp(EnablingSet, OpName, TEXT("bEnabled")));
	Fixture.Controller->SetRetargetOpEnabled(OpIndex, false);

	// a set that overrides something else about the op, and a set that has the enabling set as its parent
	const FName OtherSet = Fixture.Controller->AddNewRetargetOverrideSet(TEXT("ChangeTheScaleCopy"));
	TestTrue(TEXT("The Copy Scale override was added"), Fixture.Controller->AddPropertyOverrideToOp(OtherSet, OpName, TEXT("bCopyScale")));
	const FName ChildSet = Fixture.Controller->AddNewRetargetOverrideSet(TEXT("ChildOfTheEnablingSet"));
	TestTrue(TEXT("The child set was parented to the enabling set"), Fixture.Controller->SetParentOverrideSet(ChildSet, EnablingSet));

	// the set holds no animation (a skeleton is not one), so a run that is not refused stops before it duplicates anything, so the test cannot
	// write assets, and what matters is which check stops it
	FIKRetargetBatchOperationInputs Inputs;
	Inputs.AssetsToRetarget.Add(FAssetData(Fixture.Source.Skeleton.Get()));
	Inputs.SourceMesh = Fixture.Source.Mesh.Get();
	Inputs.TargetMesh = Fixture.Target.Mesh.Get();
	Inputs.IKRetargetAsset = Fixture.Retargeter.Get();
	Inputs.bIncludeReferencedAssets = false;

	int32 NumResults = -1;
	auto RunBatch = [&](const TArray<FName>& OverrideSets)
	{
		Inputs.InOverrideSetNames = OverrideSets;
		return CaptureScriptErrors([&]() { NumResults = UIKRetargetBatchOperation::RunBatchRetarget(Inputs).Num(); });
	};

	// no override set: the only op is disabled, so the batch is refused
	FString Raised = RunBatch({});
	TestEqual(TEXT("A disabled op with no override set returns nothing"), NumResults, 0);
	TestTrue(TEXT("A disabled op with no override set is refused"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("no enabled ops")));

	// a set that does not override bEnabled cannot enable it
	Raised = RunBatch({ OtherSet });
	TestTrue(TEXT("A set that does not override bEnabled is still refused"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("no enabled ops")));

	// the set that overrides bEnabled can, and so can a child of it
	Raised = RunBatch({ EnablingSet });
	TestFalse(TEXT("A set that can enable the op keeps the batch from being refused"), Raised.Contains(TEXT("cannot retarget anything")));
	TestTrue(TEXT("The run only stops because the set has no animation"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("No animations were retargeted")));

	Raised = RunBatch({ ChildSet });
	TestFalse(TEXT("A child of a set that can enable the op keeps the batch from being refused"), Raised.Contains(TEXT("cannot retarget anything")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetOverrideReadyTest, "Animation.IKRig.Scripting.BatchRetarget.OverrideSetsThatCanChangeWhatAnOpNeedsAreNotRefused", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetOverrideReadyTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// an enabled op that retargets chains cannot run here, because the IK Rigs have no chains to map
	const int32 ChainsOpIndex = Fixture.Controller->AddRetargetOp(FIKRetargetFKChainsOp::StaticStruct());
	TestTrue(TEXT("An FK chains op was added"), ChainsOpIndex != INDEX_NONE);
	const FName ChainsOpName = Fixture.Controller->GetOpName(ChainsOpIndex);

	// next to a pin bone op that is ready but disabled
	const int32 PinOpIndex = Fixture.Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct());
	TestTrue(TEXT("A pin bone op was added"), PinOpIndex != INDEX_NONE);
	Fixture.Controller->SetRetargetOpEnabled(PinOpIndex, false);
	const FName PinOpName = Fixture.Controller->GetOpName(PinOpIndex);

	// a set that overrides the IK Rig of the chains op, which can change what it needs to run, and a set that only overrides the Copy Scale of the
	// disabled pin bone op, which cannot make either of them run
	const FName IKRigSet = Fixture.Controller->AddNewRetargetOverrideSet(TEXT("UseAnotherIKRig"));
	TestTrue(TEXT("The IK Rig override was added"), Fixture.Controller->AddPropertyOverrideToOp(IKRigSet, ChainsOpName, TEXT("IKRigAsset")));
	const FName PinSet = Fixture.Controller->AddNewRetargetOverrideSet(TEXT("ChangeThePinBoneScaleCopy"));
	TestTrue(TEXT("The Copy Scale override was added"), Fixture.Controller->AddPropertyOverrideToOp(PinSet, PinOpName, TEXT("bCopyScale")));

	// the set holds no animation (a skeleton is not one), so a run that is not refused stops before it duplicates anything, so the test cannot
	// write assets, and what matters is which check stops it
	FIKRetargetBatchOperationInputs Inputs;
	Inputs.AssetsToRetarget.Add(FAssetData(Fixture.Source.Skeleton.Get()));
	Inputs.SourceMesh = Fixture.Source.Mesh.Get();
	Inputs.TargetMesh = Fixture.Target.Mesh.Get();
	Inputs.IKRetargetAsset = Fixture.Retargeter.Get();
	Inputs.bIncludeReferencedAssets = false;

	int32 NumResults = -1;
	auto RunBatch = [&](const TArray<FName>& OverrideSets)
	{
		Inputs.InOverrideSetNames = OverrideSets;
		return CaptureScriptErrors([&]() { NumResults = UIKRetargetBatchOperation::RunBatchRetarget(Inputs).Num(); });
	};

	FString Raised = RunBatch({});
	TestEqual(TEXT("Ops that cannot run with no override set return nothing"), NumResults, 0);
	TestTrue(TEXT("Ops that cannot run with no override set are refused"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("none of its enabled ops can run")));

	// a set that only touches the other op does not help the chains op, and the Copy Scale does not enable the pin bone op
	Raised = RunBatch({ PinSet });
	TestTrue(TEXT("A set that overrides neither op in a way that helps is still refused"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("none of its enabled ops can run")));

	// a set that overrides the IK Rig of the chains op might make it run, so the batch is let through
	Raised = RunBatch({ IKRigSet });
	TestFalse(TEXT("A set that overrides what an op needs keeps the batch from being refused"), Raised.Contains(TEXT("cannot retarget anything")));
	TestTrue(TEXT("The run only stops because the set has no animation"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("No animations were retargeted")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetEditorInstanceTest, "Animation.IKRig.Scripting.BatchRetarget.LeavesTheEditorInstancesOfTheOpsAlone", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetEditorInstanceTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// an op that cannot run, so the batch is refused after it has initialized a processor to find that out
	const int32 ChainsOpIndex = Fixture.Controller->AddRetargetOp(FIKRetargetFKChainsOp::StaticStruct());
	TestTrue(TEXT("An FK chains op was added"), ChainsOpIndex != INDEX_NONE);
	const FName ChainsOpName = Fixture.Controller->GetOpName(ChainsOpIndex);

	// The Retarget Editor points the ops of the asset at its running copies (it reads them for the profiling display), and a processor that
	// a batch initializes for itself does the same, but is gone when the batch returns. Stand in for the editor's copy, and check that
	// the batch puts the pointers back.
	FIKRetargetFKChainsOp EditorCopy;
	auto PointAtEditorCopy = [&]()
	{
		FIKRetargetOpBase* ChainsOp = Fixture.Controller->GetRetargetOpByName(ChainsOpName);
		ChainsOp->EditorInstance = &EditorCopy;
		ChainsOp->GetSettings()->EditorInstance = EditorCopy.GetSettings();
	};
	auto StillPointsAtEditorCopy = [&]()
	{
		const FIKRetargetOpBase* ChainsOp = Fixture.Controller->GetRetargetOpByName(ChainsOpName);
		return ChainsOp->EditorInstance == &EditorCopy && ChainsOp->GetSettingsConst()->EditorInstance == EditorCopy.GetSettings();
	};

	// the set holds no animation (a skeleton is not one), so a run that is not refused stops before it duplicates anything, so the test cannot
	// write assets
	FIKRetargetBatchOperationInputs Inputs;
	Inputs.AssetsToRetarget.Add(FAssetData(Fixture.Source.Skeleton.Get()));
	Inputs.SourceMesh = Fixture.Source.Mesh.Get();
	Inputs.TargetMesh = Fixture.Target.Mesh.Get();
	Inputs.IKRetargetAsset = Fixture.Retargeter.Get();
	Inputs.bIncludeReferencedAssets = false;

	PointAtEditorCopy();
	FString Raised = CaptureScriptErrors([&]() { UIKRetargetBatchOperation::RunBatchRetarget(Inputs); });
	TestTrue(TEXT("The batch is refused"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("none of its enabled ops can run")));
	TestTrue(TEXT("A refused batch leaves the op pointing at the editor's copy"), StillPointsAtEditorCopy());

	// and the same when the batch is not refused, because a pin bone op can run
	TestTrue(TEXT("A pin bone op was added"), Fixture.Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct()) != INDEX_NONE);
	PointAtEditorCopy();
	Raised = CaptureScriptErrors([&]() { UIKRetargetBatchOperation::RunBatchRetarget(Inputs); });
	TestFalse(TEXT("A pin bone op that can run keeps the batch from being refused"), Raised.Contains(TEXT("cannot retarget anything")));
	TestTrue(TEXT("A batch that is not refused leaves the op pointing at the editor's copy"), StillPointsAtEditorCopy());

	// the stand-in is about to go out of scope
	FIKRetargetOpBase* ChainsOp = Fixture.Controller->GetRetargetOpByName(ChainsOpName);
	ChainsOp->EditorInstance = nullptr;
	ChainsOp->GetSettings()->EditorInstance = nullptr;

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
