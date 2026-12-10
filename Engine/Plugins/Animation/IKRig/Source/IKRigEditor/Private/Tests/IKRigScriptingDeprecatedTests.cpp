// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargetDeprecated.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/RetargetOps/PelvisMotionOp.h"
#include "Rig/Solvers/IKRigFullBodyIK.h"
#include "RigEditor/IKRigController.h"

#include "IKRigScriptingTestUtils.h"

// These tests cover the deprecated IK Rig and IK Retargeter controller functions that a script can still call. Each one raises a script error
// that names the call that replaced it, and changes nothing. Everything is built in memory, so nothing is written to disk.

namespace UE::IKRigEditor::Tests
{
	// Raised errors and the warnings logged next to them, registered as expected so the tests also pass where log warnings are errors.
	// The patterns also apply to the text of a failed assertion, so do not quote a raised message in one (see TestRaisedNothing).
	inline void ExpectDeprecatedCallWarnings(FAutomationTestBase& Test)
	{
		static const TCHAR* const Warnings[] =
		{
			TEXT("GetBoneSettings: "), TEXT("GetGoalSettingsForSolver: "), TEXT("GetRootSettings: "), TEXT("SetRootSettings: "),
			TEXT("GetGlobalSettings: "), TEXT("SetGlobalSettings: "), TEXT("GetRetargetChainSettings: "), TEXT("SetRetargetChainSettings: "),
			TEXT("GetAllChainSettings: "),
		};
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	// A retargeter in its own in-memory package, transactional like an asset in the editor, so a test can see whether a call dirties it.
	struct FDeprecatedApiRetargeter
	{
		FTestCharacter Source;
		FTestCharacter Target;
		TStrongObjectPtr<UIKRetargeter> Retargeter;
		UIKRetargeterController* Controller = nullptr;

		FDeprecatedApiRetargeter()
		{
			UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/IKRigDeprecatedApiTest_%s"), *FGuid::NewGuid().ToString()));
			Retargeter.Reset(NewObject<UIKRetargeter>(Package, TEXT("RTG_Test"), RF_Public | RF_Transactional));
			Controller = UIKRetargeterController::GetController(Retargeter.Get());
			if (Controller)
			{
				Controller->SetIKRig(ERetargetSourceOrTarget::Source, Source.IKRig.Get());
				Controller->SetIKRig(ERetargetSourceOrTarget::Target, Target.IKRig.Get());
			}
		}

		// clears the dirty flag and returns the version, so a test can see what the next call changes
		int32 StartWatching() const
		{
			Retargeter->GetPackage()->SetDirtyFlag(false);
			return Retargeter->GetVersion();
		}

		bool IsDirty() const
		{
			return Retargeter->GetPackage()->IsDirty();
		}
	};

	// Calls a function of Object that takes one name and returns a settings struct, the way a script does, and returns the named FName field
	// of the struct it returned. Reflection keeps the solver's settings types (which are not exported) out of this module.
	// Returns NAME_None if the function or the field is not there.
	inline FName CallAndReadNameField(UObject* Object, const TCHAR* FunctionName, const FName Argument, const TCHAR* FieldName)
	{
		UFunction* Function = Object ? Object->FindFunction(FunctionName) : nullptr;
		if (!Function)
		{
			return NAME_None;
		}

		const FStructProperty* Returned = CastField<FStructProperty>(Function->GetReturnProperty());
		const FNameProperty* Field = Returned ? CastField<FNameProperty>(Returned->Struct->FindPropertyByName(FieldName)) : nullptr;
		const FNameProperty* Parameter = nullptr;
		for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			if (!It->HasAnyPropertyFlags(CPF_ReturnParm))
			{
				Parameter = CastField<FNameProperty>(*It);
				break;
			}
		}
		if (!Field || !Parameter)
		{
			return NAME_None;
		}

		TArray<uint8> Params;
		Params.SetNumZeroed(Function->ParmsSize);
		Function->InitializeStruct(Params.GetData());
		Parameter->SetPropertyValue_InContainer(Params.GetData(), Argument);
		Object->ProcessEvent(Function, Params.GetData());
		const FName Result = Field->GetPropertyValue(Field->ContainerPtrToValuePtr<void>(Returned->ContainerPtrToValuePtr<void>(Params.GetData())));
		Function->DestroyStruct(Params.GetData());
		return Result;
	}

	// Sets one double setting of an op through its controller's GetSettings and SetSettings, the way a script does. Reflection keeps the op's
	// settings type (which is not exported) out of this module. Returns false if the functions or the setting are not there.
	inline bool SetOpDoubleSetting(UObject* OpController, const TCHAR* SettingName, const double Value)
	{
		UFunction* GetSettings = OpController ? OpController->FindFunction(TEXT("GetSettings")) : nullptr;
		UFunction* SetSettings = OpController ? OpController->FindFunction(TEXT("SetSettings")) : nullptr;
		const FStructProperty* Returned = GetSettings ? CastField<FStructProperty>(GetSettings->GetReturnProperty()) : nullptr;
		const FStructProperty* Argument = nullptr;
		if (SetSettings)
		{
			TFieldIterator<FProperty> It(SetSettings);
			if (It && It->HasAnyPropertyFlags(CPF_Parm))
			{
				Argument = CastField<FStructProperty>(*It);
			}
		}
		const FDoubleProperty* Setting = Returned ? CastField<FDoubleProperty>(Returned->Struct->FindPropertyByName(SettingName)) : nullptr;
		if (!Returned || !Argument || Argument->Struct != Returned->Struct || !Setting)
		{
			return false;
		}

		TArray<uint8> GetParams, SetParams;
		GetParams.SetNumZeroed(GetSettings->ParmsSize);
		SetParams.SetNumZeroed(SetSettings->ParmsSize);
		GetSettings->InitializeStruct(GetParams.GetData());
		SetSettings->InitializeStruct(SetParams.GetData());
		OpController->ProcessEvent(GetSettings, GetParams.GetData());
		void* SettingsToSet = Argument->ContainerPtrToValuePtr<void>(SetParams.GetData());
		Argument->CopyCompleteValue(SettingsToSet, Returned->ContainerPtrToValuePtr<void>(GetParams.GetData()));
		Setting->SetPropertyValue_InContainer(SettingsToSet, Value);
		OpController->ProcessEvent(SetSettings, SetParams.GetData());
		GetSettings->DestroyStruct(GetParams.GetData());
		SetSettings->DestroyStruct(SetParams.GetData());
		return true;
	}

	// the index of the Pelvis Motion op in the stack, or INDEX_NONE
	inline int32 FindPelvisMotionOp(const UIKRetargeterController* Controller)
	{
		for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps(); ++OpIndex)
		{
			const FIKRetargetOpBase* Op = Controller->GetRetargetOpByIndex(OpIndex);
			if (Op && Op->GetType() == FIKRetargetPelvisMotionOp::StaticStruct())
			{
				return OpIndex;
			}
		}
		return INDEX_NONE;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerDeprecatedGettersTest, "Animation.IKRig.Scripting.Controller.DeprecatedGettersNameTheReplacement", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigControllerDeprecatedGettersTest, "Animation.IKRig.Scripting.Controller.DeprecatedGettersNameTheReplacement", TEXT("[Retargeting]"))

bool FIKRigControllerDeprecatedGettersTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectDeprecatedCallWarnings(*this);

	// a rig with a Full Body IK solver, a goal connected to it, and a bone with settings
	FTestCharacter Character;
	UIKRigController* Controller = Character.RigController;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}
	const int32 SolverIndex = Controller->AddSolver(FIKRigFullBodyIKSolver::StaticStruct());
	Controller->SetStartBone(TEXT("Pelvis"), SolverIndex);
	const FName GoalName = Controller->AddNewGoal(TEXT("FootGoal"), TEXT("Foot"));
	Controller->ConnectGoalToSolver(GoalName, SolverIndex);
	if (!TestTrue(TEXT("The goal is connected to the solver"), Controller->IsGoalConnectedToSolver(GoalName, SolverIndex))
		|| !TestTrue(TEXT("The bone gets settings"), Controller->AddBoneSetting(TEXT("Spine"), SolverIndex)))
	{
		return false;
	}
	const TArray<FName> BonesWithSettingsBefore = Controller->GetBonesWithSettings(SolverIndex);
	const TArray<FName> GoalsWithSettingsBefore = Controller->GetGoalsWithSettings(SolverIndex);
	const int32 NumGoalsBefore = Controller->GetAllGoals().Num();

	// the deprecated getters raise, name the call that replaced them, and return nothing
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	UObject* BoneSettings = Controller;
	FString Raised = CaptureScriptErrors([&]() { BoneSettings = Controller->GetBoneSettings(TEXT("Spine"), SolverIndex); });
	TestNull(TEXT("GetBoneSettings returns nothing"), BoneSettings);
	TestTrue(TEXT("GetBoneSettings raises a script error"), Raised.Contains(TEXT("GetBoneSettings")) && Raised.Contains(TEXT("deprecated")));
	TestTrue(TEXT("GetBoneSettings names the replacement call"), Raised.Contains(TEXT("GetSolverController(SolverIndex)")) && Raised.Contains(TEXT("get_solver_controller(solver_index).get_bone_settings(bone_name)")));

	UObject* GoalSettings = Controller;
	Raised = CaptureScriptErrors([&]() { GoalSettings = Controller->GetGoalSettingsForSolver(GoalName, SolverIndex); });
	TestNull(TEXT("GetGoalSettingsForSolver returns nothing"), GoalSettings);
	TestTrue(TEXT("GetGoalSettingsForSolver raises a script error"), Raised.Contains(TEXT("GetGoalSettingsForSolver")) && Raised.Contains(TEXT("deprecated")));
	TestTrue(TEXT("GetGoalSettingsForSolver names the replacement call"), Raised.Contains(TEXT("GetSolverController(SolverIndex)")) && Raised.Contains(TEXT("get_solver_controller(solver_index).get_goal_settings(goal_name)")));

	// they raise the same way for a solver index or a name that does not exist
	Raised = CaptureScriptErrors([&]() { Controller->GetBoneSettings(TEXT("NoSuchBone"), 99); });
	TestTrue(TEXT("GetBoneSettings raises for a solver that does not exist"), Raised.Contains(TEXT("get_solver_controller(solver_index).get_bone_settings(bone_name)")));
	Raised = CaptureScriptErrors([&]() { Controller->GetGoalSettingsForSolver(TEXT("NoSuchGoal"), 99); });
	TestTrue(TEXT("GetGoalSettingsForSolver raises for a solver that does not exist"), Raised.Contains(TEXT("get_solver_controller(solver_index).get_goal_settings(goal_name)")));
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	// they change nothing
	TestTrue(TEXT("The bones with settings are unchanged"), Controller->GetBonesWithSettings(SolverIndex) == BonesWithSettingsBefore);
	TestTrue(TEXT("The goals with settings are unchanged"), Controller->GetGoalsWithSettings(SolverIndex) == GoalsWithSettingsBefore);
	TestEqual(TEXT("The goals are unchanged"), Controller->GetAllGoals().Num(), NumGoalsBefore);

	// the calls they name work
	UIKRigSolverControllerBase* SolverController = Controller->GetSolverController(SolverIndex);
	if (!TestNotNull(TEXT("The solver has a controller"), SolverController))
	{
		return false;
	}
	FName ReadBone = NAME_None;
	Raised = CaptureScriptErrors([&]() { ReadBone = CallAndReadNameField(SolverController, TEXT("GetBoneSettings"), TEXT("Spine"), TEXT("Bone")); });
	TestRaisedNothing(*this, TEXT("The solver controller's GetBoneSettings raises nothing"), Raised);
	TestEqual(TEXT("The solver controller's GetBoneSettings returns the bone's settings"), ReadBone, FName(TEXT("Spine")));
	FName ReadGoal = NAME_None;
	Raised = CaptureScriptErrors([&]() { ReadGoal = CallAndReadNameField(SolverController, TEXT("GetGoalSettings"), GoalName, TEXT("Goal")); });
	TestRaisedNothing(*this, TEXT("The solver controller's GetGoalSettings raises nothing"), Raised);
	TestEqual(TEXT("The solver controller's GetGoalSettings returns the goal's settings"), ReadGoal, GoalName);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterSetRootSettingsTest, "Animation.IKRig.Scripting.Retargeter.SetRootSettingsRaisesAndNamesPelvisMotionOp", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargeterSetRootSettingsTest, "Animation.IKRig.Scripting.Retargeter.SetRootSettingsRaisesAndNamesPelvisMotionOp", TEXT("[Retargeting]"))

bool FIKRetargeterSetRootSettingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectDeprecatedCallWarnings(*this);

	FDeprecatedApiRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	const URetargetRootSettings* LegacyRootSettings = Fixture.Retargeter->GetRootSettingsUObject();
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	if (!TestNotNull(TEXT("The retargeter has its legacy root settings"), LegacyRootSettings))
	{
		return false;
	}

	FTargetRootSettings NewRootSettings;
	NewRootSettings.RotationAlpha = 0.25f;
	NewRootSettings.TranslationAlpha = 0.5f;
	NewRootSettings.ScaleVertical = 2.0f;

	// without a Pelvis Motion op, both calls raise, say how to add one, and change nothing
	{
		const float LegacyRotationAlphaBefore = LegacyRootSettings->Settings.RotationAlpha;
		const int32 VersionBefore = Fixture.StartWatching();
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		FString Raised = CaptureScriptErrors([&]() { Controller->SetRootSettings(NewRootSettings); });
		TestTrue(TEXT("SetRootSettings raises without a Pelvis Motion op"), Raised.Contains(TEXT("SetRootSettings")) && Raised.Contains(TEXT("Pelvis Motion")));
		TestTrue(TEXT("SetRootSettings without a Pelvis Motion op says how to add one"), Raised.Contains(FIKRetargetPelvisMotionOp::StaticStruct()->GetPathName()) && Raised.Contains(TEXT("add_retarget_op")));
		Raised = CaptureScriptErrors([&]() { Controller->GetRootSettings(); });
		TestTrue(TEXT("GetRootSettings raises without a Pelvis Motion op"), Raised.Contains(TEXT("GetRootSettings")) && Raised.Contains(TEXT("Pelvis Motion")));
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
		TestFalse(TEXT("SetRootSettings without a Pelvis Motion op does not mark the retargeter as modified"), Fixture.IsDirty());
		TestEqual(TEXT("SetRootSettings without a Pelvis Motion op leaves the version alone"), Fixture.Retargeter->GetVersion(), VersionBefore);
		TestEqual(TEXT("SetRootSettings without a Pelvis Motion op leaves the legacy root settings alone"), LegacyRootSettings->Settings.RotationAlpha, LegacyRotationAlphaBefore);
	}

	// with a Pelvis Motion op, both calls raise, name the op and the op controller call, and change nothing
	const int32 PelvisOpIndex = Controller->AddRetargetOp(FIKRetargetPelvisMotionOp::StaticStruct());
	FIKRetargetPelvisMotionOp* PelvisOp = Fixture.Retargeter->GetFirstRetargetOpOfType<FIKRetargetPelvisMotionOp>();
	if (!TestEqual(TEXT("The Pelvis Motion op is in the stack"), FindPelvisMotionOp(Controller), PelvisOpIndex) || !TestNotNull(TEXT("Pelvis Motion op"), PelvisOp))
	{
		return false;
	}
	const FString PelvisOpName = Controller->GetOpName(PelvisOpIndex).ToString();
	{
		const double RotationAlphaBefore = PelvisOp->Settings.RotationAlpha;
		const double TranslationAlphaBefore = PelvisOp->Settings.TranslationAlpha;
		const double ScaleVerticalBefore = PelvisOp->Settings.ScaleVertical;
		const float LegacyRotationAlphaBefore = LegacyRootSettings->Settings.RotationAlpha;
		const int32 VersionBefore = Fixture.StartWatching();
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		FString Raised = CaptureScriptErrors([&]() { Controller->SetRootSettings(NewRootSettings); });
		TestTrue(TEXT("SetRootSettings raises"), Raised.Contains(TEXT("SetRootSettings")) && Raised.Contains(TEXT("deprecated")));
		TestTrue(TEXT("SetRootSettings names the Pelvis Motion op"), Raised.Contains(PelvisOpName) && Raised.Contains(FString::Printf(TEXT("index %d"), PelvisOpIndex)));
		TestTrue(TEXT("SetRootSettings names the op controller call"), Raised.Contains(TEXT("GetOpController(OpIndex)")) && Raised.Contains(TEXT("get_op_controller(op_index).set_settings(settings)")));
		Raised = CaptureScriptErrors([&]() { Controller->GetRootSettings(); });
		TestTrue(TEXT("GetRootSettings raises"), Raised.Contains(TEXT("GetRootSettings")) && Raised.Contains(TEXT("deprecated")));
		TestTrue(TEXT("GetRootSettings names the op controller call"), Raised.Contains(PelvisOpName) && Raised.Contains(TEXT("get_op_controller(op_index).get_settings()")));
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
		TestFalse(TEXT("SetRootSettings does not mark the retargeter as modified"), Fixture.IsDirty());
		TestEqual(TEXT("SetRootSettings leaves the version alone"), Fixture.Retargeter->GetVersion(), VersionBefore);
		TestEqual(TEXT("SetRootSettings leaves the legacy root settings alone"), LegacyRootSettings->Settings.RotationAlpha, LegacyRotationAlphaBefore);
		TestEqual(TEXT("SetRootSettings leaves the op's rotation alpha alone"), PelvisOp->Settings.RotationAlpha, RotationAlphaBefore);
		TestEqual(TEXT("SetRootSettings leaves the op's translation alpha alone"), PelvisOp->Settings.TranslationAlpha, TranslationAlphaBefore);
		TestEqual(TEXT("SetRootSettings leaves the op's vertical scale alone"), PelvisOp->Settings.ScaleVertical, ScaleVerticalBefore);
	}

	// the call it names reaches the op
	UIKRetargetOpControllerBase* PelvisController = Controller->GetOpController(PelvisOpIndex);
	if (!TestNotNull(TEXT("The Pelvis Motion op has a controller"), PelvisController))
	{
		return false;
	}
	bool bSet = false;
	const int32 VersionBefore = Fixture.StartWatching();
	const FString Raised = CaptureScriptErrors([&]() { bSet = SetOpDoubleSetting(PelvisController, TEXT("RotationAlpha"), 0.25); });
	TestTrue(TEXT("The Pelvis Motion op controller has GetSettings and SetSettings"), bSet);
	TestRaisedNothing(*this, TEXT("The Pelvis Motion op controller's SetSettings raises nothing"), Raised);
	TestEqual(TEXT("The Pelvis Motion op controller's SetSettings reaches the op"), PelvisOp->Settings.RotationAlpha, 0.25);
	TestNotEqual(TEXT("The Pelvis Motion op controller's SetSettings changes the version"), Fixture.Retargeter->GetVersion(), VersionBefore);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterDeprecatedSettingsTest, "Animation.IKRig.Scripting.Retargeter.DeprecatedSettingsFunctionsNameTheReplacement", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargeterDeprecatedSettingsTest, "Animation.IKRig.Scripting.Retargeter.DeprecatedSettingsFunctionsNameTheReplacement", TEXT("[Retargeting]"))

bool FIKRetargeterDeprecatedSettingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectDeprecatedCallWarnings(*this);

	FDeprecatedApiRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}
	Controller->AddDefaultOps();

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	const UIKRetargetGlobalSettings* LegacyGlobalSettings = Fixture.Retargeter->GetGlobalSettingsUObject();
	if (!TestNotNull(TEXT("The retargeter has its legacy global settings"), LegacyGlobalSettings))
	{
		return false;
	}
	const bool bWarpingBefore = LegacyGlobalSettings->Settings.bWarping;

	// one legacy chain entry, so the test can see that a refused set leaves an existing entry alone
	// (old assets still carry these; only the retargeter's own loading code writes them, so the test adds one directly)
	URetargetChainSettings* LegacySpine = NewObject<URetargetChainSettings>(Fixture.Retargeter.Get());
	LegacySpine->TargetChain = TEXT("Spine");
	LegacySpine->Settings.IK.BlendToSource = 0.25f;
	const_cast<TArray<TObjectPtr<URetargetChainSettings>>&>(Fixture.Retargeter->GetAllChainSettings()).Add(LegacySpine);
	if (!TestTrue(TEXT("The retargeter has the legacy Spine entry"), Fixture.Retargeter->GetChainSettingsByName(TEXT("Spine")) != nullptr))
	{
		return false;
	}
	const int32 NumOpsBefore = Controller->GetNumRetargetOps();
	const int32 VersionBefore = Fixture.StartWatching();

	// each deprecated call raises, names the op controller call that replaced it, and changes nothing
	FRetargetGlobalSettings NewGlobalSettings;
	NewGlobalSettings.bWarping = !bWarpingBefore;
	FString Raised = CaptureScriptErrors([&]() { Controller->SetGlobalSettings(NewGlobalSettings); });
	TestTrue(TEXT("SetGlobalSettings raises"), Raised.Contains(TEXT("SetGlobalSettings")) && Raised.Contains(TEXT("deprecated")));
	TestTrue(TEXT("SetGlobalSettings names the replacement calls"), Raised.Contains(TEXT("set_retarget_op_enabled(op_index, is_enabled)")) && Raised.Contains(TEXT("get_op_controller(op_index)")));
	Raised = CaptureScriptErrors([&]() { Controller->GetGlobalSettings(); });
	TestTrue(TEXT("GetGlobalSettings raises"), Raised.Contains(TEXT("GetGlobalSettings")) && Raised.Contains(TEXT("get_op_controller(op_index)")));

	bool bChainSet = true;
	FTargetChainSettings NewSpineSettings;
	NewSpineSettings.IK.BlendToSource = 0.75f;
	Raised = CaptureScriptErrors([&]() { bChainSet = Controller->SetRetargetChainSettings(TEXT("Spine"), NewSpineSettings); });
	TestFalse(TEXT("SetRetargetChainSettings returns false"), bChainSet);
	TestEqual(TEXT("SetRetargetChainSettings leaves the existing legacy Spine entry alone"), LegacySpine->Settings.IK.BlendToSource, 0.25f);
	TestTrue(TEXT("SetRetargetChainSettings raises"), Raised.Contains(TEXT("SetRetargetChainSettings")) && Raised.Contains(TEXT("deprecated")));
	TestTrue(TEXT("SetRetargetChainSettings names the replacement call"), Raised.Contains(TEXT("get_op_controller(op_index)")));
	Raised = CaptureScriptErrors([&]() { Controller->GetRetargetChainSettings(TEXT("Spine")); });
	TestTrue(TEXT("GetRetargetChainSettings raises"), Raised.Contains(TEXT("GetRetargetChainSettings")) && Raised.Contains(TEXT("get_op_controller(op_index)")));
	Raised = CaptureScriptErrors([&]() { Controller->GetAllChainSettings(); });
	TestTrue(TEXT("GetAllChainSettings raises"), Raised.Contains(TEXT("GetAllChainSettings")) && Raised.Contains(TEXT("get_op_controller(op_index)")));

	TestFalse(TEXT("The deprecated calls do not mark the retargeter as modified"), Fixture.IsDirty());
	TestEqual(TEXT("The deprecated calls leave the version alone"), Fixture.Retargeter->GetVersion(), VersionBefore);
	TestEqual(TEXT("SetGlobalSettings leaves the legacy global settings alone"), LegacyGlobalSettings->Settings.bWarping, bWarpingBefore);
	TestEqual(TEXT("The deprecated calls leave the op stack alone"), Controller->GetNumRetargetOps(), NumOpsBefore);
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
