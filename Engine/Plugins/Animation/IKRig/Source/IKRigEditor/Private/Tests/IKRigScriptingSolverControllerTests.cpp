// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Misc/AutomationTest.h"
#include "ScopedTransaction.h"
#include "StructUtils/InstancedStruct.h"

#include "IKRigLogger.h"
#include "Rig/IKRigDefinition.h"
#include "Rig/IKRigProcessor.h"
#include "Rig/Solvers/IKRigBodyMoverSolver.h"
#include "Rig/Solvers/IKRigFullBodyIK.h"
#include "Rig/Solvers/IKRigLimbSolver.h"
#include "Rig/Solvers/IKRigPoleSolver.h"
#include "Rig/Solvers/IKRigSetTransform.h"
#include "Rig/Solvers/IKRigStretchLimb.h"
#include "RigEditor/IKRigController.h"

#include "IKRigScriptingTestUtils.h"

// These tests cover the scripting controllers of the IK Rig solvers (UE-403404): their setters mark the IK Rig as modified, are recorded in the
// caller's transaction and re-initialize the rig, and a controller whose solver is gone refuses instead of touching freed memory.
// The IK Rig is made in memory, in a package that is never saved.

namespace UE::IKRigEditor::Tests
{
	// An IK Rig in a package and transactional, like an asset, so that marking it as modified dirties its package and an edit made inside a
	// transaction can be undone. It is on the test character's mesh, has a goal on the foot, and counts how often it asks to be re-initialized.
	struct FSolverControllerFixture
	{
		FTestCharacter Character;
		TStrongObjectPtr<UIKRigDefinition> IKRig;
		UIKRigController* Controller = nullptr;
		int32 NumReinitialized = 0;
		FDelegateHandle ReinitializedHandle;

		FSolverControllerFixture()
		{
			UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/IKRigSolverControllerTest_%s"), *FGuid::NewGuid().ToString()));
			IKRig.Reset(NewObject<UIKRigDefinition>(Package, TEXT("IK_Test"), RF_Public | RF_Transactional));
			Controller = UIKRigController::GetController(IKRig.Get());
			if (Controller)
			{
				Controller->SetSkeletalMesh(Character.Mesh.Get());
				Controller->AddNewGoal(TEXT("FootGoal"), TEXT("Foot"));
				ReinitializedHandle = Controller->OnIKRigNeedsInitialized().AddLambda([this](UIKRigDefinition* InIKRig)
				{
					if (InIKRig == IKRig.Get())
					{
						++NumReinitialized;
					}
				});
			}
		}

		~FSolverControllerFixture()
		{
			if (Controller)
			{
				Controller->OnIKRigNeedsInitialized().Remove(ReinitializedHandle);
			}
		}

		UPackage* GetPackage() const
		{
			return IKRig->GetPackage();
		}

		// clears the package's dirty flag and the re-initialize count, so a check after this sees only what came next
		void StartWatching()
		{
			GetPackage()->SetDirtyFlag(false);
			NumReinitialized = 0;
		}
	};

	template<typename ControllerType>
	ControllerType* GetSolverControllerAs(UIKRigController* Controller, const int32 SolverIndex)
	{
		return Cast<ControllerType>(Controller->GetSolverController(SolverIndex));
	}

	inline void ExpectSolverGoneWarnings(FAutomationTestBase& Test)
	{
		Test.AddExpectedMessagePlain(TEXT("The solver this controller edited is gone"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigSolverControllerSettersTest, "Animation.IKRig.Scripting.SolverController.SettersMarkTheRigModifiedAndReinitializeIt", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigSolverControllerSettersTest, "Animation.IKRig.Scripting.SolverController.SettersMarkTheRigModifiedAndReinitializeIt", TEXT("[Retargeting]"))

bool FIKRigSolverControllerSettersTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	FSolverControllerFixture Fixture;
	UIKRigController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	// one solver of every type, with a goal and bone settings where the solver has them
	const int32 FBIKIndex = Controller->AddSolver(FIKRigFullBodyIKSolver::StaticStruct());
	Controller->SetStartBone(TEXT("Root"), FBIKIndex);
	TestTrue(TEXT("The goal is connected to the FBIK solver"), Controller->ConnectGoalToSolver(TEXT("FootGoal"), FBIKIndex));
	TestTrue(TEXT("Settings are added to the Thigh on the FBIK solver"), Controller->AddBoneSetting(TEXT("Thigh"), FBIKIndex));
	const int32 BodyMoverIndex = Controller->AddSolver(FIKRigBodyMoverSolver::StaticStruct());
	Controller->SetStartBone(TEXT("Pelvis"), BodyMoverIndex);
	TestTrue(TEXT("The goal is connected to the Body Mover solver"), Controller->ConnectGoalToSolver(TEXT("FootGoal"), BodyMoverIndex));
	const int32 LimbIndex = Controller->AddSolver(FIKRigLimbSolver::StaticStruct());
	const int32 PoleIndex = Controller->AddSolver(FIKRigPoleSolver::StaticStruct());
	const int32 SetTransformIndex = Controller->AddSolver(FIKRigSetTransform::StaticStruct());
	const int32 StretchLimbIndex = Controller->AddSolver(FIKRigStretchLimbSolver::StaticStruct());
	TestTrue(TEXT("Settings are added to the Spine on the Stretch Limb solver"), Controller->AddBoneSetting(TEXT("Spine"), StretchLimbIndex));

	// each edit raises nothing, marks the IK Rig as modified and re-initializes it
	auto CheckEdit = [this, &Fixture](const TCHAR* What, TFunction<void()>&& Edit)
	{
		Fixture.StartWatching();
		const FString Raised = CaptureScriptErrors(MoveTemp(Edit));
		TestRaisedNothing(*this, *FString::Printf(TEXT("%s raises nothing"), What), Raised);
		TestTrue(*FString::Printf(TEXT("%s marks the IK Rig as modified"), What), Fixture.GetPackage()->IsDirty());
		TestTrue(*FString::Printf(TEXT("%s re-initializes the IK Rig"), What), Fixture.NumReinitialized > 0);
	};

	if (UIKRigFBIKController* FBIK = GetSolverControllerAs<UIKRigFBIKController>(Controller, FBIKIndex); TestNotNull(TEXT("FBIK controller"), FBIK))
	{
		FIKRigFBIKSettings Settings = FBIK->GetSolverSettings();
		Settings.Iterations = 23;
		CheckEdit(TEXT("FBIK SetSolverSettings"), [&]() { FBIK->SetSolverSettings(Settings); });
		TestEqual(TEXT("FBIK SetSolverSettings applies"), FBIK->GetSolverSettings().Iterations, 23);

		FIKRigFBIKGoalSettings GoalSettings = FBIK->GetGoalSettings(TEXT("FootGoal"));
		GoalSettings.StrengthAlpha = 0.25f;
		CheckEdit(TEXT("FBIK SetGoalSettings"), [&]() { FBIK->SetGoalSettings(TEXT("FootGoal"), GoalSettings); });
		TestEqual(TEXT("FBIK SetGoalSettings applies"), FBIK->GetGoalSettings(TEXT("FootGoal")).StrengthAlpha, 0.25f);

		FIKRigFBIKBoneSettings BoneSettings = FBIK->GetBoneSettings(TEXT("Thigh"));
		BoneSettings.RotationStiffness = 0.5f;
		CheckEdit(TEXT("FBIK SetBoneSettings"), [&]() { FBIK->SetBoneSettings(TEXT("Thigh"), BoneSettings); });
		TestEqual(TEXT("FBIK SetBoneSettings applies"), FBIK->GetBoneSettings(TEXT("Thigh")).RotationStiffness, 0.5f);

		CheckEdit(TEXT("SetEnabled"), [&]() { FBIK->SetEnabled(false); });
		TestFalse(TEXT("SetEnabled applies"), Controller->GetSolverEnabled(FBIKIndex));
	}

	if (UIKRigBodyMoverController* BodyMover = GetSolverControllerAs<UIKRigBodyMoverController>(Controller, BodyMoverIndex); TestNotNull(TEXT("Body Mover controller"), BodyMover))
	{
		FIKRigBodyMoverSettings Settings = BodyMover->GetSolverSettings();
		Settings.PositionAlpha = 0.5f;
		CheckEdit(TEXT("Body Mover SetSolverSettings"), [&]() { BodyMover->SetSolverSettings(Settings); });
		TestEqual(TEXT("Body Mover SetSolverSettings applies"), BodyMover->GetSolverSettings().PositionAlpha, 0.5f);

		FIKRigBodyMoverGoalSettings GoalSettings = BodyMover->GetGoalSettings(TEXT("FootGoal"));
		GoalSettings.InfluenceMultiplier = 2.0f;
		CheckEdit(TEXT("Body Mover SetGoalSettings"), [&]() { BodyMover->SetGoalSettings(TEXT("FootGoal"), GoalSettings); });
		TestEqual(TEXT("Body Mover SetGoalSettings applies"), BodyMover->GetGoalSettings(TEXT("FootGoal")).InfluenceMultiplier, 2.0f);
	}

	if (UIKRigLimbSolverController* Limb = GetSolverControllerAs<UIKRigLimbSolverController>(Controller, LimbIndex); TestNotNull(TEXT("Limb controller"), Limb))
	{
		FIKRigLimbSolverSettings Settings = Limb->GetSolverSettings();
		Settings.ReachPrecision = 0.5f;
		CheckEdit(TEXT("Limb SetSolverSettings"), [&]() { Limb->SetSolverSettings(Settings); });
		TestEqual(TEXT("Limb SetSolverSettings applies"), Limb->GetSolverSettings().ReachPrecision, 0.5f);
	}

	if (UIKRigPoleSolverController* Pole = GetSolverControllerAs<UIKRigPoleSolverController>(Controller, PoleIndex); TestNotNull(TEXT("Pole controller"), Pole))
	{
		FIKRigPoleSolverSettings Settings = Pole->GetSolverSettings();
		Settings.Alpha = 0.5f;
		CheckEdit(TEXT("Pole SetSolverSettings"), [&]() { Pole->SetSolverSettings(Settings); });
		TestEqual(TEXT("Pole SetSolverSettings applies"), Pole->GetSolverSettings().Alpha, 0.5f);
	}

	if (UIKRigSetTransformController* SetTransform = GetSolverControllerAs<UIKRigSetTransformController>(Controller, SetTransformIndex); TestNotNull(TEXT("Set Transform controller"), SetTransform))
	{
		FIKRigSetTransformSettings Settings = SetTransform->GetSolverSettings();
		Settings.Alpha = 0.5f;
		CheckEdit(TEXT("Set Transform SetSolverSettings"), [&]() { SetTransform->SetSolverSettings(Settings); });
		TestEqual(TEXT("Set Transform SetSolverSettings applies"), SetTransform->GetSolverSettings().Alpha, 0.5f);
	}

	if (UIKRigStretchLimbController* StretchLimb = GetSolverControllerAs<UIKRigStretchLimbController>(Controller, StretchLimbIndex); TestNotNull(TEXT("Stretch Limb controller"), StretchLimb))
	{
		FIKRigStretchLimbSettings Settings = StretchLimb->GetSolverSettings();
		Settings.Iterations = 14;
		CheckEdit(TEXT("Stretch Limb SetSolverSettings"), [&]() { StretchLimb->SetSolverSettings(Settings); });
		TestEqual(TEXT("Stretch Limb SetSolverSettings applies"), StretchLimb->GetSolverSettings().Iterations, 14);

		FIKRigStretchLimbBoneSettings BoneSettings = StretchLimb->GetBoneSettings(TEXT("Spine"));
		BoneSettings.SquashDirection = FVector(0.0, 1.0, 0.0);
		CheckEdit(TEXT("Stretch Limb SetBoneSettings"), [&]() { StretchLimb->SetBoneSettings(TEXT("Spine"), BoneSettings); });
		TestEqual(TEXT("Stretch Limb SetBoneSettings applies"), StretchLimb->GetBoneSettings(TEXT("Spine")).SquashDirection, FVector(0.0, 1.0, 0.0));
	}

	// a rig with an empty solver entry (a solver type that is missing, which ValidateIKRig reports) still re-initializes after an edit
	{
		const int32 EmptyIndex = Controller->AddSolver(FIKRigLimbSolver::StaticStruct());
		if (FInstancedStruct* EmptyEntry = Controller->GetSolverStructAtIndex(EmptyIndex); TestNotNull(TEXT("The solver entry to empty"), EmptyEntry))
		{
			EmptyEntry->Reset();
			if (UIKRigPoleSolverController* Pole = GetSolverControllerAs<UIKRigPoleSolverController>(Controller, PoleIndex); TestNotNull(TEXT("Pole controller"), Pole))
			{
				FIKRigPoleSolverSettings Settings = Pole->GetSolverSettings();
				Settings.Alpha = 0.75f;
				CheckEdit(TEXT("Pole SetSolverSettings in a rig with an empty solver entry"), [&]() { Pole->SetSolverSettings(Settings); });
				TestEqual(TEXT("Pole SetSolverSettings in a rig with an empty solver entry applies"), Pole->GetSolverSettings().Alpha, 0.75f);
			}
		}
		Controller->RemoveSolver(EmptyIndex);
	}

	// a rig with a goal entry that garbage collection nulled (an undo can leave one) still re-initializes after an edit
	{
		FArrayProperty* GoalsProperty = FindFProperty<FArrayProperty>(UIKRigDefinition::StaticClass(), TEXT("Goals"));
		UIKRigFBIKController* FBIK = GetSolverControllerAs<UIKRigFBIKController>(Controller, FBIKIndex);
		if (TestNotNull(TEXT("The IK Rig's Goals property"), GoalsProperty) && TestNotNull(TEXT("FBIK controller"), FBIK))
		{
			FScriptArrayHelper Goals(GoalsProperty, GoalsProperty->ContainerPtrToValuePtr<void>(Fixture.IKRig.Get()));
			const int32 NullIndex = Goals.AddValue();
			TestTrue(TEXT("The IK Rig has a null goal entry"), Fixture.IKRig->GetGoalArray().IsValidIndex(NullIndex) && Fixture.IKRig->GetGoalArray()[NullIndex] == nullptr);

			FIKRigFBIKSettings Settings = FBIK->GetSolverSettings();
			Settings.Iterations = 21;
			CheckEdit(TEXT("FBIK SetSolverSettings in a rig with a null goal entry"), [&]() { FBIK->SetSolverSettings(Settings); });
			TestEqual(TEXT("FBIK SetSolverSettings in a rig with a null goal entry applies"), FBIK->GetSolverSettings().Iterations, 21);

			Goals.RemoveValues(NullIndex);
		}
	}

	// a setter refuses a goal or bone the solver has no settings for, and changes nothing
	{
		AddExpectedMessagePlain(TEXT("has no settings on this solver"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		UIKRigFBIKController* FBIK = GetSolverControllerAs<UIKRigFBIKController>(Controller, FBIKIndex);
		UIKRigBodyMoverController* BodyMover = GetSolverControllerAs<UIKRigBodyMoverController>(Controller, BodyMoverIndex);
		if (TestNotNull(TEXT("FBIK controller"), FBIK) && TestNotNull(TEXT("Body Mover controller"), BodyMover))
		{
			auto CheckRefused = [this, &Fixture](const TCHAR* What, const TCHAR* Expected, TFunction<void()>&& Edit)
			{
				Fixture.StartWatching();
				const FString Raised = CaptureScriptErrors(MoveTemp(Edit));
				TestTrue(*FString::Printf(TEXT("%s raises a script error that names it"), What), Raised.Contains(Expected));
				TestFalse(*FString::Printf(TEXT("%s does not mark the IK Rig as modified"), What), Fixture.GetPackage()->IsDirty());
				TestEqual(*FString::Printf(TEXT("%s does not re-initialize the IK Rig"), What), Fixture.NumReinitialized, 0);
			};
			CheckRefused(TEXT("FBIK SetGoalSettings for a goal it does not have"), TEXT("SetGoalSettings: Goal has no settings on this solver: NoSuchGoal."),
				[&]() { FBIK->SetGoalSettings(TEXT("NoSuchGoal"), FIKRigFBIKGoalSettings()); });
			CheckRefused(TEXT("FBIK SetBoneSettings for a bone with no settings"), TEXT("SetBoneSettings: Bone has no settings on this solver: Spine."),
				[&]() { FBIK->SetBoneSettings(TEXT("Spine"), FIKRigFBIKBoneSettings()); });
			CheckRefused(TEXT("Body Mover SetGoalSettings for a goal it does not have"), TEXT("SetGoalSettings: Goal has no settings on this solver: NoSuchGoal."),
				[&]() { BodyMover->SetGoalSettings(TEXT("NoSuchGoal"), FIKRigBodyMoverGoalSettings()); });
		}
	}

	// reading changes nothing
	if (UIKRigFBIKController* FBIK = GetSolverControllerAs<UIKRigFBIKController>(Controller, FBIKIndex))
	{
		Fixture.StartWatching();
		FBIK->GetSolverSettings();
		FBIK->GetEnabled();
		TestFalse(TEXT("Reading through a solver controller does not mark the IK Rig as modified"), Fixture.GetPackage()->IsDirty());
		TestEqual(TEXT("Reading through a solver controller does not re-initialize the IK Rig"), Fixture.NumReinitialized, 0);
	}

	// connecting a goal through the IK Rig's controller marks the rig as modified too
	Fixture.StartWatching();
	TestTrue(TEXT("The goal is connected to the Limb solver"), Controller->ConnectGoalToSolver(TEXT("FootGoal"), LimbIndex));
	TestTrue(TEXT("ConnectGoalToSolver marks the IK Rig as modified"), Fixture.GetPackage()->IsDirty());

	// an edit made inside a caller's transaction is recorded in it, so undo puts the setting back
	if (GEditor && GEditor->Trans)
	{
		UIKRigPoleSolverController* Pole = GetSolverControllerAs<UIKRigPoleSolverController>(Controller, PoleIndex);
		if (TestNotNull(TEXT("Pole controller"), Pole))
		{
			FIKRigPoleSolverSettings Settings = Pole->GetSolverSettings();
			const float AlphaBefore = Settings.Alpha;
			Settings.Alpha = 0.125f;
			{
				FScopedTransaction Transaction(NSLOCTEXT("IKRigSolverControllerTests", "SetPoleSettings", "Set Pole Settings"));
				Pole->SetSolverSettings(Settings);
			}
			GEditor->UndoTransaction();
			UIKRigPoleSolverController* PoleAfterUndo = GetSolverControllerAs<UIKRigPoleSolverController>(Controller, PoleIndex);
			if (TestNotNull(TEXT("Pole controller after undo"), PoleAfterUndo))
			{
				TestEqual(TEXT("Undo puts the solver setting back"), PoleAfterUndo->GetSolverSettings().Alpha, AlphaBefore);
			}
		}
	}
	else
	{
		AddInfo(TEXT("No editor transaction buffer, so undo is not checked."));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigSolverControllerGoneTest, "Animation.IKRig.Scripting.SolverController.RefusesWhenItsSolverIsGone", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigSolverControllerGoneTest, "Animation.IKRig.Scripting.SolverController.RefusesWhenItsSolverIsGone", TEXT("[Retargeting]"))

bool FIKRigSolverControllerGoneTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectSolverGoneWarnings(*this);

	FSolverControllerFixture Fixture;
	UIKRigController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	const int32 FBIKIndex = Controller->AddSolver(FIKRigFullBodyIKSolver::StaticStruct());
	Controller->SetStartBone(TEXT("Root"), FBIKIndex);
	TestTrue(TEXT("The goal is connected to the FBIK solver"), Controller->ConnectGoalToSolver(TEXT("FootGoal"), FBIKIndex));
	const int32 LimbIndex = Controller->AddSolver(FIKRigLimbSolver::StaticStruct());

	// removing a solver destroys it, so a controller kept for it refuses every function instead of reading freed memory, and changes nothing
	UIKRigFBIKController* FBIK = GetSolverControllerAs<UIKRigFBIKController>(Controller, FBIKIndex);
	if (!TestNotNull(TEXT("FBIK controller"), FBIK))
	{
		return false;
	}
	TestTrue(TEXT("The FBIK solver is removed"), Controller->RemoveSolver(FBIKIndex));
	{
		Fixture.StartWatching();
		int32 Iterations = -1;
		bool bEnabled = true;
		FIKRigFBIKSettings Settings;
		Settings.Iterations = 99;
		FIKRigFBIKGoalSettings GoalSettings;
		FIKRigFBIKBoneSettings BoneSettings;

		FString Raised = CaptureScriptErrors([&]() { Iterations = FBIK->GetSolverSettings().Iterations; });
		TestTrue(TEXT("Reading the settings through a controller kept for a removed solver raises"), Raised.Contains(TEXT("GetSolverSettings")) && Raised.Contains(TEXT("GetSolverController")));
		TestEqual(TEXT("It reads the default settings"), Iterations, FIKRigFBIKSettings().Iterations);

		for (const TPair<const TCHAR*, TFunction<void()>>& Call : TArray<TPair<const TCHAR*, TFunction<void()>>>
		{
			{ TEXT("SetSolverSettings"), [&]() { FBIK->SetSolverSettings(Settings); } },
			{ TEXT("GetGoalSettings"), [&]() { FBIK->GetGoalSettings(TEXT("FootGoal")); } },
			{ TEXT("SetGoalSettings"), [&]() { FBIK->SetGoalSettings(TEXT("FootGoal"), GoalSettings); } },
			{ TEXT("GetBoneSettings"), [&]() { FBIK->GetBoneSettings(TEXT("Thigh")); } },
			{ TEXT("SetBoneSettings"), [&]() { FBIK->SetBoneSettings(TEXT("Thigh"), BoneSettings); } },
			{ TEXT("SetEnabled"), [&]() { FBIK->SetEnabled(false); } },
			{ TEXT("GetEnabled"), [&]() { bEnabled = FBIK->GetEnabled(); } },
		})
		{
			Raised = CaptureScriptErrors(TFunction<void()>(Call.Value));
			TestTrue(*FString::Printf(TEXT("%s through a controller kept for a removed solver raises, naming the function"), Call.Key), Raised.Contains(Call.Key));
		}
		TestFalse(TEXT("GetEnabled through it reads false"), bEnabled);
		TestFalse(TEXT("A controller kept for a removed solver does not mark the IK Rig as modified"), Fixture.GetPackage()->IsDirty());
		TestEqual(TEXT("A controller kept for a removed solver does not re-initialize the IK Rig"), Fixture.NumReinitialized, 0);
		TestEqual(TEXT("A controller kept for a removed solver has no index in the rig"), Controller->GetIndexOfSolver(FBIK), INDEX_NONE);
	}

	// the solver that is left still has a working controller
	const int32 LimbIndexNow = LimbIndex - 1;
	UIKRigLimbSolverController* Limb = GetSolverControllerAs<UIKRigLimbSolverController>(Controller, LimbIndexNow);
	if (!TestNotNull(TEXT("Limb controller"), Limb))
	{
		return false;
	}
	FIKRigLimbSolverSettings LimbSettings = Limb->GetSolverSettings();
	const float ReachPrecisionBefore = LimbSettings.ReachPrecision;
	LimbSettings.ReachPrecision = 0.5f;
	FString Raised = CaptureScriptErrors([&]() { Limb->SetSolverSettings(LimbSettings); });
	TestRaisedNothing(*this, TEXT("The controller of a solver that was not removed still edits"), Raised);
	TestEqual(TEXT("The Limb setting is applied"), Limb->GetSolverSettings().ReachPrecision, 0.5f);
	LimbSettings.ReachPrecision = ReachPrecisionBefore;
	Limb->SetSolverSettings(LimbSettings);

	// undo restores the solver stack into new memory: the controller kept from before refuses rather than reading the old solver
	if (GEditor && GEditor->Trans)
	{
		LimbSettings.ReachPrecision = 0.25f;
		{
			FScopedTransaction Transaction(NSLOCTEXT("IKRigSolverControllerTests", "SetLimbSettings", "Set Limb Settings"));
			Limb->SetSolverSettings(LimbSettings);
		}
		GEditor->UndoTransaction();

		float ReadThroughOldController = -1.0f;
		Raised = CaptureScriptErrors([&]() { ReadThroughOldController = Limb->GetSolverSettings().ReachPrecision; });
		TestTrue(TEXT("A controller kept past an undo raises when read"), Raised.Contains(TEXT("GetSolverSettings")) && Raised.Contains(TEXT("GetSolverController")));
		TestEqual(TEXT("A controller kept past an undo reads the default settings"), ReadThroughOldController, FIKRigLimbSolverSettings().ReachPrecision);

		// so get the solver's controller again
		UIKRigLimbSolverController* LimbAfterUndo = GetSolverControllerAs<UIKRigLimbSolverController>(Controller, LimbIndexNow);
		if (TestNotNull(TEXT("Limb controller after undo"), LimbAfterUndo))
		{
			TestEqual(TEXT("Undo puts the Limb setting back"), LimbAfterUndo->GetSolverSettings().ReachPrecision, ReachPrecisionBefore);
		}
	}
	else
	{
		AddInfo(TEXT("No editor transaction buffer, so undo is not checked."));
	}

	// an IK Rig that is reloaded or deleted becomes garbage before its solvers are destroyed: a controller kept for one of its solvers refuses
	// then too, instead of editing a rig that is going away without marking anything as modified
	{
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/IKRigSolverControllerGarbageTest_%s"), *FGuid::NewGuid().ToString()));
		TStrongObjectPtr<UIKRigDefinition> DoomedRig(NewObject<UIKRigDefinition>(Package, TEXT("IK_Doomed"), RF_Public | RF_Transactional));
		UIKRigController* DoomedController = UIKRigController::GetController(DoomedRig.Get());
		if (TestNotNull(TEXT("Controller of the rig that is deleted"), DoomedController))
		{
			DoomedController->SetSkeletalMesh(Fixture.Character.Mesh.Get());
			const int32 StretchLimbIndex = DoomedController->AddSolver(FIKRigStretchLimbSolver::StaticStruct());
			UIKRigStretchLimbController* StretchLimb = GetSolverControllerAs<UIKRigStretchLimbController>(DoomedController, StretchLimbIndex);
			if (TestNotNull(TEXT("Stretch Limb controller of the rig that is deleted"), StretchLimb))
			{
				FIKRigStretchLimbSettings StretchSettings = StretchLimb->GetSolverSettings();
				StretchSettings.Iterations = 3;
				DoomedRig->MarkAsGarbage();
				Raised = CaptureScriptErrors([&]() { StretchLimb->SetSolverSettings(StretchSettings); });
				TestTrue(TEXT("A controller kept for a solver of a deleted IK Rig raises, naming the function"), Raised.Contains(TEXT("SetSolverSettings")) && Raised.Contains(TEXT("GetSolverController")));
				TestEqual(TEXT("A controller kept for a solver of a deleted IK Rig has no index in the rig"), DoomedController->GetIndexOfSolver(StretchLimb), INDEX_NONE);
				DoomedRig->ClearGarbage();
				TestTrue(TEXT("It changed nothing"), StretchLimb->GetSolverSettings().Iterations != 3);
			}
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigSolverControllerCopyTest, "Animation.IKRig.Scripting.SolverController.ACopyOfASolverGetsItsOwnController", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigSolverControllerCopyTest, "Animation.IKRig.Scripting.SolverController.ACopyOfASolverGetsItsOwnController", TEXT("[Retargeting]"))

bool FIKRigSolverControllerCopyTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectSolverGoneWarnings(*this);

	FSolverControllerFixture Fixture;
	UIKRigController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	const int32 FBIKIndex = Controller->AddSolver(FIKRigFullBodyIKSolver::StaticStruct());
	UIKRigFBIKController* AssetFBIK = GetSolverControllerAs<UIKRigFBIKController>(Controller, FBIKIndex);
	if (!TestNotNull(TEXT("FBIK controller"), AssetFBIK))
	{
		return false;
	}
	FIKRigSolverBase* AssetSolver = Controller->GetSolverAtIndex(FBIKIndex);

	// a copy of the solver (the IK Rig processor makes one to run the rig) gets its own controller, and the asset's stays on the asset's solver
	{
		FInstancedStruct SolverCopy = Fixture.IKRig->GetSolverStructs()[FBIKIndex];
		FIKRigSolverBase* CopiedSolver = SolverCopy.GetMutablePtr<FIKRigSolverBase>();
		UIKRigSolverControllerBase* CopyController = CopiedSolver ? CopiedSolver->GetSolverController(GetTransientPackage()) : nullptr;
		TestNotNull(TEXT("A copy of the solver gives a controller"), CopyController);
		TestTrue(TEXT("A copy of the solver gets its own controller, not the asset's"), CopyController && CopyController != AssetFBIK);
		TestTrue(TEXT("The asset's controller still edits the asset's solver"), AssetFBIK->SolverToControl == AssetSolver);
	}

	// the copy is gone, and the asset's controller still works
	FIKRigFBIKSettings Settings = AssetFBIK->GetSolverSettings();
	Settings.Iterations = 31;
	const FString Raised = CaptureScriptErrors([&]() { AssetFBIK->SetSolverSettings(Settings); });
	TestRaisedNothing(*this, TEXT("The asset's controller still edits after a copy of its solver is destroyed"), Raised);
	FIKRigSolverBase* SolverAfterEdit = Controller->GetSolverAtIndex(FBIKIndex);
	const FIKRigFBIKSettings* AssetSettings = SolverAfterEdit ? static_cast<const FIKRigFBIKSettings*>(SolverAfterEdit->GetSolverSettings()) : nullptr;
	if (TestNotNull(TEXT("The asset's FBIK settings"), AssetSettings) && AssetSettings)
	{
		TestEqual(TEXT("The asset's controller wrote the asset's solver"), AssetSettings->Iterations, 31);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigProcessorEmptySolverEntryTest, "Animation.IKRig.Scripting.SolverController.ProcessorRunsARigWithAnEmptySolverEntry", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigProcessorEmptySolverEntryTest, "Animation.IKRig.Scripting.SolverController.ProcessorRunsARigWithAnEmptySolverEntry", TEXT("[Retargeting]"))

bool FIKRigProcessorEmptySolverEntryTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	FSolverControllerFixture Fixture;
	UIKRigController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	// a solver on each side of an entry whose solver type is missing (a solver from a plugin that is not loaded, or a type that was removed)
	const int32 FirstIndex = Controller->AddSolver(FIKRigLimbSolver::StaticStruct());
	const int32 EmptyIndex = Controller->AddSolver(FIKRigPoleSolver::StaticStruct());
	const int32 LastIndex = Controller->AddSolver(FIKRigSetTransform::StaticStruct());
	FInstancedStruct* EmptyEntry = Controller->GetSolverStructAtIndex(EmptyIndex);
	if (!TestNotNull(TEXT("The solver entry to empty"), EmptyEntry))
	{
		return false;
	}
	EmptyEntry->Reset();

	// the processor the editor preview and the anim nodes use takes such a rig through every step without asserting, and skips only the empty entry
	const UIKRigDefinition* IKRig = Fixture.IKRig.Get();
	const USkeletalMesh* Mesh = Fixture.Character.Mesh.Get();
	FIKRigLogger Log;
	TestTrue(TEXT("The compatibility check accepts a rig with an empty solver entry"), FIKRigProcessor::IsIKRigCompatibleWithSkeleton(IKRig, FIKRigInputSkeleton(Mesh), &Log));

	FIKRigProcessor Processor;
	Processor.Initialize(IKRig, Mesh, FIKRigGoalContainer());
	if (!TestTrue(TEXT("The processor initializes with an empty solver entry"), Processor.IsInitialized()))
	{
		return false;
	}
	TestNull(TEXT("The processor keeps the empty entry empty"), Processor.GetSolver(EmptyIndex));
	TestNotNull(TEXT("The processor keeps the solver before the empty entry at its index"), Processor.GetSolver(FirstIndex));
	TestNotNull(TEXT("The processor keeps the solver after the empty entry at its index"), Processor.GetSolver(LastIndex));

	Processor.CopyAllSettingsFromAsset(IKRig);
	Processor.SetInputPoseToRefPose();
	Processor.Solve();
	TestTrue(TEXT("The processor solves a rig with an empty solver entry"), Processor.IsInitialized());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigSolverControllerInvalidInputTest, "Animation.IKRig.Scripting.SolverController.InvalidInputRaises", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigSolverControllerInvalidInputTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	AddExpectedMessagePlain(TEXT("GetGoalSettings: "), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	AddExpectedMessagePlain(TEXT("GetBoneSettings: "), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

	FSolverControllerFixture Fixture;
	UIKRigController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller) || !Controller)
	{
		return false;
	}

	// Full Body IK and Body Mover, each with the foot goal connected and Full Body IK with settings on the Thigh
	const int32 FBIKIndex = Controller->AddSolver(FIKRigFullBodyIKSolver::StaticStruct());
	Controller->SetStartBone(TEXT("Root"), FBIKIndex);
	Controller->ConnectGoalToSolver(TEXT("FootGoal"), FBIKIndex);
	Controller->AddBoneSetting(TEXT("Thigh"), FBIKIndex);
	const int32 BodyMoverIndex = Controller->AddSolver(FIKRigBodyMoverSolver::StaticStruct());
	Controller->SetStartBone(TEXT("Pelvis"), BodyMoverIndex);
	Controller->ConnectGoalToSolver(TEXT("FootGoal"), BodyMoverIndex);
	UIKRigFBIKController* FBIK = GetSolverControllerAs<UIKRigFBIKController>(Controller, FBIKIndex);
	UIKRigBodyMoverController* BodyMover = GetSolverControllerAs<UIKRigBodyMoverController>(Controller, BodyMoverIndex);
	if (!TestNotNull(TEXT("FBIK controller"), FBIK) || !FBIK || !TestNotNull(TEXT("Body Mover controller"), BodyMover) || !BodyMover)
	{
		return false;
	}

	// a goal the solver has no settings for, and a bone that has no settings, raise a script error that says so; the IK Rig is not touched
	struct FBadGet
	{
		const TCHAR* What;
		const TCHAR* Function;
		const TCHAR* Reason;
		TFunction<FName()> Get; // returns the goal or bone the returned settings are for
	};
	const FBadGet BadGets[] =
	{
		{ TEXT("FBIK GetGoalSettings with a goal that is not connected"), TEXT("GetGoalSettings"), TEXT("Goal is not connected to this solver: NoSuchGoal"),
			[FBIK]() { return FBIK->GetGoalSettings(TEXT("NoSuchGoal")).Goal; } },
		{ TEXT("Body Mover GetGoalSettings with a goal that is not connected"), TEXT("GetGoalSettings"), TEXT("Goal is not connected to this solver: NoSuchGoal"),
			[BodyMover]() { return BodyMover->GetGoalSettings(TEXT("NoSuchGoal")).Goal; } },
		{ TEXT("FBIK GetBoneSettings with a bone that has no settings"), TEXT("GetBoneSettings"), TEXT("Bone has no settings on this solver: Spine"),
			[FBIK]() { return FBIK->GetBoneSettings(TEXT("Spine")).Bone; } },
	};
	for (const FBadGet& BadGet : BadGets)
	{
		Fixture.StartWatching();
		const int32 SolverCount = Controller->GetNumSolvers();
		const FString Raised = CaptureScriptErrors([&BadGet]() { BadGet.Get(); });
		const bool bSaysWhy = Raised.Contains(FString(BadGet.Function) + TEXT(": ")) && Raised.Contains(BadGet.Reason);
		TestTrue(*FString::Printf(TEXT("%s raises a script error that names the function and says why"), BadGet.What), bSaysWhy);
		if (!bSaysWhy)
		{
			AddInfo(FString::Printf(TEXT("%s raised: [%s]"), BadGet.What, *Raised));
		}
		TestFalse(*FString::Printf(TEXT("%s does not mark the IK Rig as modified"), BadGet.What), Fixture.GetPackage()->IsDirty());
		TestEqual(*FString::Printf(TEXT("%s does not re-initialize the IK Rig"), BadGet.What), Fixture.NumReinitialized, 0);
		TestEqual(*FString::Printf(TEXT("%s leaves the solvers as they were"), BadGet.What), Controller->GetNumSolvers(), SolverCount);
	}
	TestFalse(TEXT("No settings were added to the Spine"), Controller->DoesBoneHaveSettings(TEXT("Spine")));

	// what the solver has settings for still reads back, and raises nothing
	FName GoalOfSettings;
	FName BoneOfSettings;
	FName BodyMoverGoalOfSettings;
	const FString Raised = CaptureScriptErrors([&]()
	{
		GoalOfSettings = FBIK->GetGoalSettings(TEXT("FootGoal")).Goal;
		BoneOfSettings = FBIK->GetBoneSettings(TEXT("Thigh")).Bone;
		BodyMoverGoalOfSettings = BodyMover->GetGoalSettings(TEXT("FootGoal")).Goal;
	});
	TestRaisedNothing(*this, TEXT("Reading the settings a solver has raises nothing"), Raised);
	TestEqual(TEXT("FBIK GetGoalSettings returns the connected goal's settings"), GoalOfSettings, FName(TEXT("FootGoal")));
	TestEqual(TEXT("FBIK GetBoneSettings returns the bone's settings"), BoneOfSettings, FName(TEXT("Thigh")));
	TestEqual(TEXT("Body Mover GetGoalSettings returns the connected goal's settings"), BodyMoverGoalOfSettings, FName(TEXT("FootGoal")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
