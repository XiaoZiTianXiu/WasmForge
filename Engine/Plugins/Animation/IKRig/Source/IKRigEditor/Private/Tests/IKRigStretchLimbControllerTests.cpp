// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Rig/IKRigDefinition.h"
#include "Rig/Solvers/IKRigStretchLimb.h"
#include "RigEditor/IKRigController.h"

#include "IKRigScriptingTestUtils.h"

// These tests cover the scripting controller of the Stretch Limb solver, which used to be missing: asking an IK Rig for the controller of a
// Stretch Limb solver returned nothing. Each one builds its assets in memory, so nothing is written to disk.

namespace UE::IKRigEditor::Tests
{
	inline void ExpectStretchLimbWarnings(FAutomationTestBase& Test)
	{
		static const TCHAR* const Warnings[] = { TEXT("GetBoneSettings: "), TEXT("SetBoneSettings: ") };
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigStretchLimbControllerSettingsTest, "Animation.IKRig.Scripting.StretchLimb.SolverSettingsCanBeReadAndWritten", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigStretchLimbControllerSettingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectStretchLimbWarnings(*this);

	FTestCharacter Character;
	UIKRigController* Controller = Character.RigController;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	const int32 SolverIndex = Controller->AddSolver(FIKRigStretchLimbSolver::StaticStruct());
	TestEqual(TEXT("A Stretch Limb solver is added"), SolverIndex, 0);
	Controller->SetStartBone(TEXT("Thigh"), SolverIndex);

	// the solver now has a controller, of its own type
	UIKRigSolverControllerBase* BaseController = Controller->GetSolverController(SolverIndex);
	UIKRigStretchLimbController* SolverController = Cast<UIKRigStretchLimbController>(BaseController);
	if (!TestNotNull(TEXT("The Stretch Limb solver has a controller"), SolverController))
	{
		return false;
	}
	TestTrue(TEXT("Asking again gives the same controller"), Controller->GetSolverController(SolverIndex) == SolverController);

	// the defaults read back
	FIKRigStretchLimbSettings Settings;
	FString Raised = CaptureScriptErrors([&]() { Settings = SolverController->GetSolverSettings(); });
	TestRaisedNothing(*this, TEXT("Reading the settings raises nothing"), Raised);
	const FIKRigStretchLimbSettings Defaults;
	TestEqual(TEXT("Stretching is on by default"), Settings.bEnableStretching, Defaults.bEnableStretching);
	TestEqual(TEXT("Iterations has its default"), Settings.Iterations, Defaults.Iterations);
	TestEqual(TEXT("The start bone is the one set on the solver"), Settings.StartBone, FName(TEXT("Thigh")));

	// written settings read back, including the enums
	Settings.bEnableStretching = false;
	Settings.MaximumStretchDistance = 12.5;
	Settings.StretchStartPercent = 0.5;
	Settings.RotationMode = EStretchLimbRotationMode::None;
	Settings.RotateEndBoneWithGoal = 0.25;
	Settings.Iterations = 14;
	Settings.SquashMode = EStretchLimbSquashMode::Bulge;
	Settings.SquashStrength = 80.0;
	Raised = CaptureScriptErrors([&]() { SolverController->SetSolverSettings(Settings); });
	TestRaisedNothing(*this, TEXT("Writing the settings raises nothing"), Raised);

	const FIKRigStretchLimbSettings ReadBack = SolverController->GetSolverSettings();
	TestFalse(TEXT("Stretching reads back"), ReadBack.bEnableStretching);
	TestEqual(TEXT("The maximum stretch distance reads back"), ReadBack.MaximumStretchDistance, 12.5);
	TestEqual(TEXT("The stretch start percent reads back"), ReadBack.StretchStartPercent, 0.5);
	TestTrue(TEXT("The rotation mode reads back"), ReadBack.RotationMode == EStretchLimbRotationMode::None);
	TestEqual(TEXT("The end bone rotation reads back"), ReadBack.RotateEndBoneWithGoal, 0.25);
	TestEqual(TEXT("The iterations read back"), ReadBack.Iterations, 14);
	TestTrue(TEXT("The squash mode reads back"), ReadBack.SquashMode == EStretchLimbSquashMode::Bulge);
	TestEqual(TEXT("The squash strength reads back"), ReadBack.SquashStrength, 80.0);

	// the bones and goal come from the rig, so writing settings with other values leaves them alone
	FIKRigStretchLimbSettings Other = ReadBack;
	Other.StartBone = TEXT("Foot");
	Other.EndBone = TEXT("Head");
	Other.Goal = TEXT("NoSuchGoal");
	SolverController->SetSolverSettings(Other);
	TestEqual(TEXT("The start bone is not changed by the settings"), SolverController->GetSolverSettings().StartBone, FName(TEXT("Thigh")));
	TestEqual(TEXT("The end bone is not changed by the settings"), SolverController->GetSolverSettings().EndBone, ReadBack.EndBone);
	TestEqual(TEXT("The goal is not changed by the settings"), SolverController->GetSolverSettings().Goal, ReadBack.Goal);

	// the controller can switch the solver off and on, like the other solver controllers
	SolverController->SetEnabled(false);
	TestFalse(TEXT("The solver is off"), Controller->GetSolverEnabled(SolverIndex));
	SolverController->SetEnabled(true);
	TestTrue(TEXT("The solver is on"), Controller->GetSolverEnabled(SolverIndex));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigStretchLimbControllerBoneSettingsTest, "Animation.IKRig.Scripting.StretchLimb.BoneSettingsCanBeReadAndWritten", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigStretchLimbControllerBoneSettingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectStretchLimbWarnings(*this);

	FTestCharacter Character;
	UIKRigController* Controller = Character.RigController;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	const int32 SolverIndex = Controller->AddSolver(FIKRigStretchLimbSolver::StaticStruct());
	UIKRigStretchLimbController* SolverController = Cast<UIKRigStretchLimbController>(Controller->GetSolverController(SolverIndex));
	if (!TestNotNull(TEXT("The Stretch Limb solver has a controller"), SolverController))
	{
		return false;
	}

	// a bone that has no settings yet: reading and writing raise a script error, and writing changes nothing
	FIKRigStretchLimbBoneSettings BoneSettings;
	FString Raised = CaptureScriptErrors([&]() { BoneSettings = SolverController->GetBoneSettings(TEXT("Spine")); });
	TestTrue(TEXT("Reading a bone with no settings raises a script error"), Raised.Contains(TEXT("GetBoneSettings")) && Raised.Contains(TEXT("no settings")));
	TestEqual(TEXT("It returns settings for that bone"), BoneSettings.Bone, FName(TEXT("Spine")));

	BoneSettings.SquashDirection = FVector(1.0, 0.0, 0.0);
	Raised = CaptureScriptErrors([&]() { SolverController->SetBoneSettings(TEXT("Spine"), BoneSettings); });
	TestTrue(TEXT("Writing a bone with no settings raises a script error"), Raised.Contains(TEXT("SetBoneSettings")) && Raised.Contains(TEXT("no settings")));
	TestFalse(TEXT("It does not add the settings"), Controller->DoesBoneHaveSettings(TEXT("Spine")));

	// once the rig adds settings to the bone, they read and write
	TestTrue(TEXT("Settings are added to the Spine"), Controller->AddBoneSetting(TEXT("Spine"), SolverIndex));
	Raised = CaptureScriptErrors([&]() { BoneSettings = SolverController->GetBoneSettings(TEXT("Spine")); });
	TestRaisedNothing(*this, TEXT("Reading a bone with settings raises nothing"), Raised);
	TestEqual(TEXT("The squash direction starts at its default"), BoneSettings.SquashDirection, FIKRigStretchLimbBoneSettings().SquashDirection);

	BoneSettings.SquashDirection = FVector(0.0, 1.0, 0.0);
	Raised = CaptureScriptErrors([&]() { SolverController->SetBoneSettings(TEXT("Spine"), BoneSettings); });
	TestRaisedNothing(*this, TEXT("Writing a bone with settings raises nothing"), Raised);
	TestEqual(TEXT("The squash direction reads back"), SolverController->GetBoneSettings(TEXT("Spine")).SquashDirection, FVector(0.0, 1.0, 0.0));

	// the settings belong to the bone they were written to
	TestTrue(TEXT("Settings are added to the Head"), Controller->AddBoneSetting(TEXT("Head"), SolverIndex));
	TestEqual(TEXT("Another bone keeps its own settings"), SolverController->GetBoneSettings(TEXT("Head")).SquashDirection, FIKRigStretchLimbBoneSettings().SquashDirection);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
