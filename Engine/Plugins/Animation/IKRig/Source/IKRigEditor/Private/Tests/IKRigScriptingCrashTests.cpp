// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetOps.h"
#include "Retargeter/RetargetOps/FloorConstraintOp.h"
#include "Retargeter/RetargetOps/IKChainsOp.h"
#include "Retargeter/RetargetOps/PinBoneOp.h"
#include "Retargeter/RetargetOps/RunIKRigOp.h"
#include "Retargeter/RetargetOps/RetargetCurvesOp.h"
#include "Rig/IKRigDefinition.h"
#include "Rig/Solvers/IKRigFullBodyIK.h"
#include "RigEditor/IKRigController.h"

#include "IKRigScriptingTestUtils.h"

// These tests cover scripting calls that used to take the editor down: an assert or checkNoEntry on input a script can easily send.
// Each of those calls now raises a script error, which the tests read back with CaptureScriptErrors.
// Each one builds its assets in memory, so nothing is written to disk.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigAddRetargetOpAbstractTest, "Animation.IKRig.Scripting.AddRetargetOp.AbstractOpTypesAreRejected", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigAddRetargetOpAbstractTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	TStrongObjectPtr<UIKRetargeter> Retargeter(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
	UIKRetargeterController* Controller = UIKRetargeterController::GetController(Retargeter.Get());
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	const int32 NumOpsAtStart = Controller->GetNumRetargetOps();

	int32 OpIndex = 0;
	auto AddOp = [&](const UScriptStruct* OpType)
	{
		return CaptureScriptErrors([&]() { OpIndex = Controller->AddRetargetOp(OpType); });
	};
	auto AddOpByPath = [&](const FString& OpPath)
	{
		return CaptureScriptErrors([&]() { OpIndex = Controller->AddRetargetOp(OpPath); });
	};

	// IKRetargetCurvesOpBase is marked abstract and the plain base struct has no settings: adding either used to hit checkNoEntry in GetSettings(),
	// so each is refused with a script error instead
	FString Raised = AddOp(FIKRetargetCurvesOpBase::StaticStruct());
	TestEqual(TEXT("An abstract op struct is refused"), OpIndex, INDEX_NONE);
	TestTrue(TEXT("An abstract op struct raises a script error"), Raised.Contains(TEXT("AddRetargetOp")) && Raised.Contains(TEXT("abstract")));

	Raised = AddOp(FIKRetargetOpBase::StaticStruct());
	TestEqual(TEXT("The base op struct is refused"), OpIndex, INDEX_NONE);
	TestTrue(TEXT("The base op struct raises a script error"), Raised.Contains(TEXT("AddRetargetOp")) && Raised.Contains(TEXT("abstract")));

	Raised = AddOpByPath(FIKRetargetCurvesOpBase::StaticStruct()->GetPathName());
	TestEqual(TEXT("An abstract op path is refused"), OpIndex, INDEX_NONE);
	TestTrue(TEXT("An abstract op path raises a script error"), Raised.Contains(TEXT("AddRetargetOp")) && Raised.Contains(TEXT("abstract")));

	TestEqual(TEXT("Refused ops leave the stack alone"), Controller->GetNumRetargetOps(), NumOpsAtStart);

	// a concrete op still goes in, without a script error
	Raised = AddOp(FIKRetargetPinBoneOp::StaticStruct());
	TestEqual(TEXT("A concrete op is added"), OpIndex, NumOpsAtStart);
	TestRaisedNothing(*this, TEXT("A concrete op raises nothing"), Raised);
	TestEqual(TEXT("The stack grew by one"), Controller->GetNumRetargetOps(), NumOpsAtStart + 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigAddRetargetOpUnknownTypeTest, "Animation.IKRig.Scripting.AddRetargetOp.UnknownOpTypesAreRejected", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigAddRetargetOpUnknownTypeTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	TStrongObjectPtr<UIKRetargeter> Retargeter(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
	UIKRetargeterController* Controller = UIKRetargeterController::GetController(Retargeter.Get());
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	const int32 NumOpsAtStart = Controller->GetNumRetargetOps();

	// a script can name a struct that does not exist, or one that is not an op: both are refused with a script error
	int32 OpIndex = 0;
	FString Raised = CaptureScriptErrors([&]() { OpIndex = Controller->AddRetargetOp(TEXT("/Script/IKRig.NoSuchOp")); });
	TestEqual(TEXT("An op path that does not exist is refused"), OpIndex, INDEX_NONE);
	TestTrue(TEXT("An op path that does not exist raises a script error"), Raised.Contains(TEXT("AddRetargetOp")) && Raised.Contains(TEXT("not found")));

	Raised = CaptureScriptErrors([&]() { OpIndex = Controller->AddRetargetOp(FIKRetargetPose::StaticStruct()->GetPathName()); });
	TestEqual(TEXT("A struct that is not an op is refused"), OpIndex, INDEX_NONE);
	TestTrue(TEXT("A struct that is not an op raises a script error"), Raised.Contains(TEXT("AddRetargetOp")) && Raised.Contains(TEXT("child of")));

	TestEqual(TEXT("Refused ops leave the stack alone"), Controller->GetNumRetargetOps(), NumOpsAtStart);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigAddRetargetOpMissingParentTest, "Animation.IKRig.Scripting.AddRetargetOp.ChildOpsNeedTheirParentOp", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigAddRetargetOpMissingParentTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	FTestRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	int32 OpIndex = 0;
	auto AddOp = [&](const UScriptStruct* OpType, const FName ParentOpName = NAME_None)
	{
		return CaptureScriptErrors([&]() { OpIndex = Controller->AddRetargetOp(OpType, ParentOpName); });
	};
	auto AddOpByPath = [&](const FString& OpPath)
	{
		return CaptureScriptErrors([&]() { OpIndex = Controller->AddRetargetOp(OpPath); });
	};

	// a child op on a stack with no Run IK Rig op used to go in without a parent: Retarget IK Goals tripped ensure(ParentOp) and got no chain settings,
	// and Floor Constraint crashed in Initialize() when the retargeter editor was open, so both are refused with a script error instead
	FString Raised = AddOp(FIKRetargetIKChainsOp::StaticStruct());
	TestEqual(TEXT("A child op on an empty stack is refused"), OpIndex, INDEX_NONE);
	TestTrue(TEXT("A child op on an empty stack raises a script error"), Raised.Contains(TEXT("AddRetargetOp")) && Raised.Contains(TEXT("the stack has none")));

	Raised = AddOpByPath(FIKRetargetFloorConstraintOp::StaticStruct()->GetPathName());
	TestEqual(TEXT("A child op path on an empty stack is refused"), OpIndex, INDEX_NONE);
	TestTrue(TEXT("A child op path on an empty stack raises a script error"), Raised.Contains(TEXT("AddRetargetOp")) && Raised.Contains(TEXT("the stack has none")));

	// an op that is not of the parent type does not count as a parent
	Raised = AddOp(FIKRetargetPinBoneOp::StaticStruct());
	if (!TestEqual(TEXT("A pin bone op is added"), OpIndex, 0))
	{
		return false;
	}
	TestRaisedNothing(*this, TEXT("An op that needs no parent raises nothing"), Raised);
	const FName PinOpName = Controller->GetOpName(0);

	Raised = AddOp(FIKRetargetIKChainsOp::StaticStruct());
	TestEqual(TEXT("A child op with no op of its parent type in the stack is refused"), OpIndex, INDEX_NONE);
	TestTrue(TEXT("A child op with no op of its parent type raises a script error"), Raised.Contains(TEXT("AddRetargetOp")) && Raised.Contains(TEXT("the stack has none")));

	// a named parent has to exist and be of the right type
	Raised = AddOp(FIKRetargetIKChainsOp::StaticStruct(), PinOpName);
	TestEqual(TEXT("A child op under a parent of the wrong type is refused"), OpIndex, INDEX_NONE);
	TestTrue(TEXT("A child op under a parent of the wrong type raises a script error"), Raised.Contains(TEXT("AddRetargetOp")) && Raised.Contains(TEXT("is not one")));

	Raised = AddOp(FIKRetargetIKChainsOp::StaticStruct(), TEXT("NoSuchOp"));
	TestEqual(TEXT("A child op under a parent that does not exist is refused"), OpIndex, INDEX_NONE);
	TestTrue(TEXT("A child op under a parent that does not exist raises a script error"), Raised.Contains(TEXT("AddRetargetOp")) && Raised.Contains(TEXT("NoSuchOp")));

	TestEqual(TEXT("Refused ops leave the stack alone"), Controller->GetNumRetargetOps(), 1);

	// once the stack has a Run IK Rig op, child ops go in under it, by type or by path, with or without naming it
	Raised = AddOp(FIKRetargetRunIKRigOp::StaticStruct());
	TestRaisedNothing(*this, TEXT("A Run IK Rig op raises nothing"), Raised);
	if (!TestTrue(TEXT("A Run IK Rig op is added"), OpIndex != INDEX_NONE))
	{
		return false;
	}
	const FName RunIKRigOpName = Controller->GetOpName(OpIndex);

	Raised = AddOp(FIKRetargetIKChainsOp::StaticStruct());
	TestRaisedNothing(*this, TEXT("A child op with its parent type in the stack raises nothing"), Raised);
	if (TestTrue(TEXT("A child op with its parent type in the stack is added"), OpIndex != INDEX_NONE))
	{
		TestEqual(TEXT("The child op is parented to the Run IK Rig op"), Controller->GetParentOpByName(Controller->GetOpName(OpIndex)), RunIKRigOpName);
	}

	Raised = AddOpByPath(FIKRetargetFloorConstraintOp::StaticStruct()->GetPathName());
	TestRaisedNothing(*this, TEXT("A child op path with its parent type in the stack raises nothing"), Raised);
	if (TestTrue(TEXT("A child op path with its parent type in the stack is added"), OpIndex != INDEX_NONE))
	{
		TestEqual(TEXT("The child op added by path is parented to the Run IK Rig op"), Controller->GetParentOpByName(Controller->GetOpName(OpIndex)), RunIKRigOpName);
	}

	Raised = AddOp(FIKRetargetIKChainsOp::StaticStruct(), RunIKRigOpName);
	TestRaisedNothing(*this, TEXT("A child op under its named parent raises nothing"), Raised);
	if (TestTrue(TEXT("A child op under its named parent is added"), OpIndex != INDEX_NONE))
	{
		TestEqual(TEXT("The child op is parented to the named Run IK Rig op"), Controller->GetParentOpByName(Controller->GetOpName(OpIndex)), RunIKRigOpName);
	}

	TestEqual(TEXT("The stack holds the pin bone op, the Run IK Rig op and three child ops"), Controller->GetNumRetargetOps(), 5);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigAddBoneSettingSolverIndexTest, "Animation.IKRig.Scripting.AddBoneSetting.UnknownSolverIndexIsRejected", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigAddBoneSettingSolverIndexTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	FTestCharacter Character;
	UIKRigController* Controller = Character.RigController;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	bool bAdded = true;
	auto AddBoneSetting = [&](const FName BoneName, const int32 SolverIndex)
	{
		return CaptureScriptErrors([&]() { bAdded = Controller->AddBoneSetting(BoneName, SolverIndex); });
	};

	// with no solvers every index is out of range, and an out of range index used to hit a bare check()
	for (const int32 SolverIndex : { 0, -1, 99 })
	{
		const FString Raised = AddBoneSetting(TEXT("Spine"), SolverIndex);
		TestFalse(*FString::Printf(TEXT("Index %d with an empty solver stack is refused"), SolverIndex), bAdded);
		TestTrue(*FString::Printf(TEXT("Index %d raises a script error"), SolverIndex), Raised.Contains(TEXT("AddBoneSetting")) && Raised.Contains(TEXT("does not exist at index")));
	}

	// with a real solver the index is fine, and a real bone gets its settings without a script error
	TestEqual(TEXT("A solver is added at index 0"), Controller->AddSolver(FIKRigFullBodyIKSolver::StaticStruct()), 0);
	FString Raised = AddBoneSetting(TEXT("Spine"), 0);
	TestTrue(TEXT("A bone setting is added for a real bone on a real solver"), bAdded);
	TestRaisedNothing(*this, TEXT("A valid call raises nothing"), Raised);

	// a bone the skeleton does not have is refused as before (this path already worked)
	AddBoneSetting(TEXT("NoSuchBone"), 0);
	TestFalse(TEXT("A bone the skeleton does not have"), bAdded);

	// the index just past the last solver is out of range
	Raised = AddBoneSetting(TEXT("Head"), 1);
	TestFalse(TEXT("The index just past the last solver is refused"), bAdded);
	TestTrue(TEXT("The index just past the last solver raises a script error"), Raised.Contains(TEXT("AddBoneSetting")) && Raised.Contains(TEXT("does not exist at index")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigStaleCurrentRetargetPoseTest, "Animation.IKRig.Scripting.RetargetPose.StaleCurrentPoseDoesNotAssert", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigStaleCurrentRetargetPoseTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	TStrongObjectPtr<UIKRetargeter> Retargeter(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
	UIKRetargeterController* Controller = UIKRetargeterController::GetController(Retargeter.Get());
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	const FQuat BoneOffset(FVector::UpVector, 0.5);
	for (const ERetargetSourceOrTarget Side : { ERetargetSourceOrTarget::Source, ERetargetSourceOrTarget::Target })
	{
		const FString SideName = Side == ERetargetSourceOrTarget::Source ? TEXT("source") : TEXT("target");

		// a new asset starts on the default pose, which reads without a script error
		TestNotNull(*FString::Printf(TEXT("%s: a new asset has a current pose"), *SideName), Retargeter->GetCurrentRetargetPose(Side));
		FString Raised = CaptureScriptErrors([&]() { Controller->GetRotationOffsetForRetargetPoseBone(TEXT("Spine"), Side); });
		TestRaisedNothing(*this, *FString::Printf(TEXT("%s: the default pose raises nothing"), *SideName), Raised);

		// point the asset at a pose that does not exist
		if (!TestTrue(*FString::Printf(TEXT("%s: wrote a stale pose name"), *SideName), SetCurrentRetargetPoseName(Retargeter.Get(), Side, TEXT("NoSuchPose"))))
		{
			return false;
		}

		// the asset getter reports that there is no such pose instead of asserting in TMap::operator[]
		TestNull(*FString::Printf(TEXT("%s: the asset has no pose for a stale name"), *SideName), Retargeter->GetCurrentRetargetPose(Side));

		// the controller repairs the name by falling back to the default pose, so the calls built on it keep working, and tells the script
		Raised = CaptureScriptErrors([&]() { Controller->SetRotationOffsetForRetargetPoseBone(TEXT("Spine"), BoneOffset, Side); });
		TestTrue(*FString::Printf(TEXT("%s: a stale pose raises a script error"), *SideName), Raised.Contains(TEXT("GetCurrentRetargetPose")) && Raised.Contains(TEXT("NoSuchPose")));
		TestTrue(*FString::Printf(TEXT("%s: the current pose is back on the default pose"), *SideName), Controller->GetCurrentRetargetPoseName(Side) == UIKRetargeter::GetDefaultPoseName());
		TestTrue(*FString::Printf(TEXT("%s: the bone offset landed in the default pose"), *SideName), Controller->GetRotationOffsetForRetargetPoseBone(TEXT("Spine"), Side).Equals(BoneOffset));
		TestNotNull(*FString::Printf(TEXT("%s: the asset has a current pose again"), *SideName), Retargeter->GetCurrentRetargetPose(Side));

		// once repaired the pose is fine, so the next call raises nothing
		Raised = CaptureScriptErrors([&]() { Controller->GetRotationOffsetForRetargetPoseBone(TEXT("Spine"), Side); });
		TestRaisedNothing(*this, *FString::Printf(TEXT("%s: the repaired pose raises nothing"), *SideName), Raised);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigSnapToGroundUnknownBoneTest, "Animation.IKRig.Scripting.RetargetPose.SnapToGroundRaisesForAnUnknownBone", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigSnapToGroundUnknownBoneTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	for (const ERetargetSourceOrTarget Side : { ERetargetSourceOrTarget::Source, ERetargetSourceOrTarget::Target })
	{
		const FString SideName = Side == ERetargetSourceOrTarget::Source ? TEXT("source") : TEXT("target");

		// lift the pelvis so that there is something for a snap to undo
		Fixture.Controller->SetRootOffsetInRetargetPose(FVector(0.0, 0.0, 10.0), Side);

		// a bone the skeleton does not have used to index the retarget pose with INDEX_NONE and take the editor down
		FString Raised = CaptureScriptErrors([&]() { Fixture.Controller->SnapBoneToGround(TEXT("NoSuchBone"), Side); });
		TestTrue(*FString::Printf(TEXT("%s: an unknown bone raises a script error"), *SideName), Raised.Contains(TEXT("SnapBoneToGround")) && Raised.Contains(TEXT("NoSuchBone")));
		TestTrue(*FString::Printf(TEXT("%s: the refused call leaves the pose alone"), *SideName), FMath::IsNearlyEqual(Fixture.Controller->GetRootOffsetInRetargetPose(Side).Z, 10.0, 0.001));

		// a real bone is still snapped, without a script error
		Raised = CaptureScriptErrors([&]() { Fixture.Controller->SnapBoneToGround(TEXT("Foot"), Side); });
		TestRaisedNothing(*this, *FString::Printf(TEXT("%s: a real bone raises nothing"), *SideName), Raised);
		TestTrue(*FString::Printf(TEXT("%s: a real bone is snapped to the ground"), *SideName), FMath::IsNearlyZero(Fixture.Controller->GetRootOffsetInRetargetPose(Side).Z, 0.001));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
