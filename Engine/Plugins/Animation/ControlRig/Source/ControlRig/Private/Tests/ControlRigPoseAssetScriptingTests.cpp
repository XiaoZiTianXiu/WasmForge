// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRig.h"
#include "Tools/ControlRigPose.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/AutomationTest.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"
#include "Templates/Function.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::ControlRig::PoseAssetTests
{
	/** Collects script errors raised while alive, pushing a script frame so UKismetSystemLibrary::RaiseScriptError reports. */
	struct FScriptErrorCapture
	{
		FScriptErrorCapture()
			: Frame(GetMutableDefault<UKismetSystemLibrary>(),
				UKismetSystemLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, RaiseScriptError)), nullptr)
		{
			Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
				[this](const UObject*, const FFrame&, const FBlueprintExceptionInfo& Info)
				{
					Errors.Add(Info.GetDescription().ToString());
				});
		}

		~FScriptErrorCapture()
		{
			FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
		}

		FScriptErrorCapture(const FScriptErrorCapture&) = delete;
		FScriptErrorCapture& operator=(const FScriptErrorCapture&) = delete;

		TArray<FString> Errors;
		FScopedClaimScriptException Claim;
		FFrame Frame;
		FDelegateHandle Handle;
	};

	/** Runs Func inside a script frame and returns each script error it raised, in order. */
	TArray<FString> CaptureScriptErrors(TFunctionRef<void()> Func)
	{
		FScriptErrorCapture Capture;
		Func();
		return MoveTemp(Capture.Errors);
	}

	/** True when exactly one error was raised and it contains Text. */
	bool IsSingleError(const TArray<FString>& Errors, const TCHAR* Text)
	{
		return Errors.Num() == 1 && Errors[0].Contains(Text);
	}

	/** A transient Control Rig with two transform controls and a transient pose asset. */
	struct FPoseAssetFixture
	{
		FPoseAssetFixture()
		{
			ControlRig.Reset(NewObject<UControlRig>(GetTransientPackage(), NAME_None, RF_Transient));
			if (ControlRig->GetHierarchy() == nullptr)
			{
				// A standalone hierarchy rather than an instance copy of the class default hierarchy.
				ControlRig->SetDynamicHierarchy(NewObject<URigHierarchy>(ControlRig.Get(), TEXT("DynamicHierarchy"), RF_Transient));
			}
			PoseAsset.Reset(NewObject<UControlRigPoseAsset>(GetTransientPackage(), NAME_None, RF_Transient));

			URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
			URigHierarchyController* Controller = Hierarchy ? Hierarchy->GetController(true) : nullptr;
			if (!Controller)
			{
				return;
			}
			FRigControlSettings Settings;
			Settings.ControlType = ERigControlType::EulerTransform;
			Settings.AnimationType = ERigControlAnimationType::AnimationControl;
			for (const FName Name : { ControlA, ControlB })
			{
				Controller->AddControl(Name, FRigElementKey(), Settings, FRigControlValue::Make<FEulerTransform>(FEulerTransform::Identity),
					FTransform::Identity, FTransform::Identity, false);
			}
		}

		bool IsValid() const
		{
			const URigHierarchy* Hierarchy = ControlRig ? ControlRig->GetHierarchy() : nullptr;
			return Hierarchy && PoseAsset
				&& Hierarchy->Find<FRigControlElement>(FRigElementKey(ControlA, ERigElementType::Control))
				&& Hierarchy->Find<FRigControlElement>(FRigElementKey(ControlB, ERigElementType::Control));
		}

		const FName ControlA = TEXT("ControlA");
		const FName ControlB = TEXT("ControlB");
		TStrongObjectPtr<UControlRig> ControlRig;
		TStrongObjectPtr<UControlRigPoseAsset> PoseAsset;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigPoseAssetNullRigTest, "AI.ControlRig.PoseAsset.NullControlRig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigPoseAssetNullRigTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRig::PoseAssetTests;
	TStrongObjectPtr<UControlRigPoseAsset> PoseAsset(NewObject<UControlRigPoseAsset>(GetTransientPackage(), NAME_None, RF_Transient));

	TestTrue(TEXT("SavePose rejects a null rig"), IsSingleError(CaptureScriptErrors([&PoseAsset]() { PoseAsset->SavePose(nullptr, true); }),
		TEXT("SavePose: The Control Rig is null")));
	TestTrue(TEXT("PastePose rejects a null rig"), IsSingleError(CaptureScriptErrors([&PoseAsset]() { PoseAsset->PastePose(nullptr); }),
		TEXT("PastePose: The Control Rig is null")));
	TestTrue(TEXT("SelectControls rejects a null rig"), IsSingleError(CaptureScriptErrors([&PoseAsset]() { PoseAsset->SelectControls(nullptr); }),
		TEXT("SelectControls: The Control Rig is null")));
	FControlRigControlPose OutPose;
	TestTrue(TEXT("GetCurrentPose rejects a null rig"), IsSingleError(CaptureScriptErrors([&PoseAsset, &OutPose]() { PoseAsset->GetCurrentPose(nullptr, OutPose); }),
		TEXT("GetCurrentPose: The Control Rig is null")));
	bool bMatched = true;
	TestTrue(TEXT("DoesMirrorMatch rejects a null rig"), IsSingleError(CaptureScriptErrors([&PoseAsset, &bMatched]() { bMatched = PoseAsset->DoesMirrorMatch(nullptr, TEXT("Control")); }),
		TEXT("DoesMirrorMatch: The Control Rig is null")));
	TestFalse(TEXT("DoesMirrorMatch returns false for a null rig"), bMatched);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigPoseAssetSaveAndSelectTest, "AI.ControlRig.PoseAsset.SaveAndSelect",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigPoseAssetSaveAndSelectTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRig::PoseAssetTests;
	FPoseAssetFixture Fixture;
	if (!TestTrue(TEXT("Fixture rig has its controls"), Fixture.IsValid()))
	{
		return false;
	}
	UControlRig* ControlRig = Fixture.ControlRig.Get();
	UControlRigPoseAsset* PoseAsset = Fixture.PoseAsset.Get();

	ControlRig->ClearControlSelection();
	TestTrue(TEXT("SavePose with no selection and bUseAll false raises"),
		IsSingleError(CaptureScriptErrors([PoseAsset, ControlRig]() { PoseAsset->SavePose(ControlRig, false); }), TEXT("SavePose: No controls are selected")));
	TestEqual(TEXT("A rejected save leaves the pose empty"), PoseAsset->GetControlNames().Num(), 0);

	TestEqual(TEXT("SavePose with bUseAll stores every control without errors"),
		CaptureScriptErrors([PoseAsset, ControlRig]() { PoseAsset->SavePose(ControlRig, true); }).Num(), 0);
	const TArray<FName> Names = PoseAsset->GetControlNames();
	TestTrue(TEXT("Pose stores ControlA"), Names.Contains(Fixture.ControlA));
	TestTrue(TEXT("Pose stores ControlB"), Names.Contains(Fixture.ControlB));

	ControlRig->SelectControl(Fixture.ControlA, true);
	TestEqual(TEXT("SavePose of the selection succeeds"),
		CaptureScriptErrors([PoseAsset, ControlRig]() { PoseAsset->SavePose(ControlRig, false); }).Num(), 0);
	const TArray<FName> SelectedNames = PoseAsset->GetControlNames();
	TestTrue(TEXT("Selection-only save stores only the selected control"), SelectedNames.Num() == 1 && SelectedNames.Contains(Fixture.ControlA));

	PoseAsset->SavePose(ControlRig, true);
	ControlRig->ClearControlSelection();
	TestEqual(TEXT("SelectControls succeeds"), CaptureScriptErrors([PoseAsset, ControlRig]() { PoseAsset->SelectControls(ControlRig); }).Num(), 0);
	TestTrue(TEXT("SelectControls selects ControlA"), ControlRig->IsControlSelected(Fixture.ControlA));
	TestTrue(TEXT("SelectControls selects ControlB"), ControlRig->IsControlSelected(Fixture.ControlB));

	FControlRigControlPose CurrentPose;
	TestEqual(TEXT("GetCurrentPose succeeds"), CaptureScriptErrors([PoseAsset, ControlRig, &CurrentPose]() { PoseAsset->GetCurrentPose(ControlRig, CurrentPose); }).Num(), 0);
	TestEqual(TEXT("GetCurrentPose captures every control"), CurrentPose.GetControlNames().Num(), 2);

	bool bMatched = true;
	TestEqual(TEXT("DoesMirrorMatch succeeds on a valid rig"), CaptureScriptErrors([PoseAsset, ControlRig, &bMatched, &Fixture]() { bMatched = PoseAsset->DoesMirrorMatch(ControlRig, Fixture.ControlA); }).Num(), 0);
	TestFalse(TEXT("A control without a left/right counterpart has no mirror match"), bMatched);

	PoseAsset->ReplaceControlName(Fixture.ControlA, TEXT("MissingA"));
	PoseAsset->ReplaceControlName(Fixture.ControlB, TEXT("MissingB"));
	TestTrue(TEXT("SelectControls raises when none of the pose's controls exist on the rig"),
		IsSingleError(CaptureScriptErrors([PoseAsset, ControlRig]() { PoseAsset->SelectControls(ControlRig); }), TEXT("SelectControls: None of the pose's controls exist")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigPoseAssetPasteTest, "AI.ControlRig.PoseAsset.Paste",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigPoseAssetPasteTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRig::PoseAssetTests;
	FPoseAssetFixture Fixture;
	if (!TestTrue(TEXT("Fixture rig has its controls"), Fixture.IsValid()))
	{
		return false;
	}
	UControlRig* ControlRig = Fixture.ControlRig.Get();
	UControlRigPoseAsset* PoseAsset = Fixture.PoseAsset.Get();
	URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
	const FRigElementKey KeyA(Fixture.ControlA, ERigElementType::Control);

	const FTransform Stored(FQuat::Identity, FVector(10.0, 20.0, 30.0));
	Hierarchy->SetLocalTransform(KeyA, Stored);
	PoseAsset->SavePose(ControlRig, true);
	Hierarchy->SetLocalTransform(KeyA, FTransform::Identity);

	ControlRig->ClearControlSelection();
	TestTrue(TEXT("PastePose raises with no selected controls"),
		IsSingleError(CaptureScriptErrors([PoseAsset, ControlRig]() { PoseAsset->PastePose(ControlRig); }), TEXT("PastePose: No controls are selected")));
	TestTrue(TEXT("A rejected paste leaves the control unchanged"), Hierarchy->GetLocalTransform(KeyA).GetLocation().IsNearlyZero());

	ControlRig->SelectControl(Fixture.ControlA, true);
	TestEqual(TEXT("PastePose onto the selection succeeds"), CaptureScriptErrors([PoseAsset, ControlRig]() { PoseAsset->PastePose(ControlRig); }).Num(), 0);
	TestTrue(TEXT("Pasted control reaches the stored location"), Hierarchy->GetLocalTransform(KeyA).GetLocation().Equals(Stored.GetLocation(), 0.01));

	ControlRig->ClearControlSelection();
	Hierarchy->SetLocalTransform(KeyA, FTransform::Identity);
	PoseAsset->PastePose(ControlRig);
	TestTrue(TEXT("Native callers keep the silent no-selection paste"), Hierarchy->GetLocalTransform(KeyA).GetLocation().IsNearlyZero());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigPoseAssetReplaceControlNameTest, "AI.ControlRig.PoseAsset.ReplaceControlName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigPoseAssetReplaceControlNameTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRig::PoseAssetTests;
	FPoseAssetFixture Fixture;
	if (!TestTrue(TEXT("Fixture rig has its controls"), Fixture.IsValid()))
	{
		return false;
	}
	UControlRigPoseAsset* PoseAsset = Fixture.PoseAsset.Get();
	PoseAsset->SavePose(Fixture.ControlRig.Get(), true);

	TestTrue(TEXT("Renaming a control not in the pose raises"),
		IsSingleError(CaptureScriptErrors([PoseAsset]() { PoseAsset->ReplaceControlName(TEXT("NotInPose"), TEXT("Other")); }), TEXT("The pose has no control named 'NotInPose'")));
	TestTrue(TEXT("Renaming to an empty name raises"),
		IsSingleError(CaptureScriptErrors([PoseAsset, &Fixture]() { PoseAsset->ReplaceControlName(Fixture.ControlA, NAME_None); }), TEXT("The new control name is empty")));
	TestTrue(TEXT("Renaming onto an existing pose control raises"),
		IsSingleError(CaptureScriptErrors([PoseAsset, &Fixture]() { PoseAsset->ReplaceControlName(Fixture.ControlA, Fixture.ControlB); }), TEXT("The pose already has a control named 'ControlB'")));
	TestTrue(TEXT("Rejected renames leave the pose unchanged"), PoseAsset->GetControlNames().Contains(Fixture.ControlA));

	TestEqual(TEXT("A valid rename succeeds"), CaptureScriptErrors([PoseAsset, &Fixture]() { PoseAsset->ReplaceControlName(Fixture.ControlA, TEXT("Renamed")); }).Num(), 0);
	const TArray<FName> Names = PoseAsset->GetControlNames();
	TestTrue(TEXT("Renamed control is in the pose"), Names.Contains(FName(TEXT("Renamed"))));
	TestFalse(TEXT("Old name is gone"), Names.Contains(Fixture.ControlA));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
