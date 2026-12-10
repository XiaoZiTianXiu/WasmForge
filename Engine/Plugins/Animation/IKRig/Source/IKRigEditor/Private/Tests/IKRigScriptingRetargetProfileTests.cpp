// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetProfile.h"
#include "Retargeter/RetargetOps/PinBoneOp.h"

#include "IKRigScriptingTestUtils.h"

// These tests cover the op controllers a retarget profile hands out (URetargetProfileLibrary::GetOpControllerFromRetargetProfile): they edit
// the profile they were given, a copy of a profile gets its own, and the controller of a profile that is gone refuses instead of touching
// freed memory (from Python the profile is a temporary copy). Everything is built in memory.

namespace UE::IKRigEditor::Tests
{
	// Raised errors, registered as expected so the tests also pass where log warnings are errors. The patterns also apply to the text of a
	// failed assertion, so do not quote a raised message in one.
	inline void ExpectProfileControllerWarnings(FAutomationTestBase& Test)
	{
		static const TCHAR* const Warnings[] = { TEXT("The op this controller edited is gone"), TEXT("GetSettings: "), TEXT("SetSettings: ") };
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	// whether the Pin Bone op's settings in a profile are enabled
	inline bool IsPinBoneEnabledInProfile(const FRetargetProfile& Profile)
	{
		return !Profile.RetargetOpProfiles.IsEmpty() && Profile.RetargetOpProfiles[0].SettingsToApply.Get<FIKRetargetPinBoneOpSettings>().bEnabled;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetProfileControllerTest, "Animation.IKRig.Scripting.RetargetProfile.ControllersEditTheirProfileAndRefuseWhenItIsGone", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargetProfileControllerTest, "Animation.IKRig.Scripting.RetargetProfile.ControllersEditTheirProfileAndRefuseWhenItIsGone", TEXT("[Retargeting]"))

bool FIKRetargetProfileControllerTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectProfileControllerWarnings(*this);

	// a retargeter with one Pin Bone op, and a profile copied from it
	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}
	const int32 OpIndex = Fixture.Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct());
	const FName OpName = Fixture.Controller->GetOpName(OpIndex);
	FRetargetProfile Profile = URetargetProfileLibrary::CopyRetargetProfileFromRetargetAsset(Fixture.Retargeter.Get());
	if (!TestEqual(TEXT("The profile holds the Pin Bone op's settings"), Profile.RetargetOpProfiles.Num(), 1))
	{
		return false;
	}
	const bool bEnabledBefore = IsPinBoneEnabledInProfile(Profile);

	// the controller edits the profile it was given, as a Blueprint uses it, and leaves the retargeter alone
	UIKRetargetPinBoneController* Controller = Cast<UIKRetargetPinBoneController>(URetargetProfileLibrary::GetOpControllerFromRetargetProfile(Profile, OpName));
	if (!TestNotNull(TEXT("The profile hands out a Pin Bone controller"), Controller))
	{
		return false;
	}
	FIKRetargetPinBoneOpSettings Settings = Controller->GetSettings();
	Settings.bEnabled = !bEnabledBefore;
	FString Raised = CaptureScriptErrors([&]() { Controller->SetSettings(Settings); });
	TestRaisedNothing(*this, TEXT("Editing a profile through its controller raises nothing"), Raised);
	TestEqual(TEXT("The edit lands in the profile"), IsPinBoneEnabledInProfile(Profile), !bEnabledBefore);
	TestTrue(TEXT("The same op gets the same controller"), URetargetProfileLibrary::GetOpControllerFromRetargetProfile(Profile, OpName) == Controller);
	TestNull(TEXT("An op the profile does not have gets no controller"), URetargetProfileLibrary::GetOpControllerFromRetargetProfile(Profile, TEXT("NoSuchOp")));

	// a copy of the profile gets its own controller, and editing through it leaves the original alone
	FRetargetProfile Copy = Profile;
	UIKRetargetPinBoneController* CopyController = Cast<UIKRetargetPinBoneController>(URetargetProfileLibrary::GetOpControllerFromRetargetProfile(Copy, OpName));
	TestTrue(TEXT("A copy of the profile gets its own controller"), CopyController && CopyController != Controller);
	if (CopyController)
	{
		FIKRetargetPinBoneOpSettings CopySettings = CopyController->GetSettings();
		CopySettings.bEnabled = bEnabledBefore;
		CopyController->SetSettings(CopySettings);
		TestEqual(TEXT("Editing the copy changes the copy"), IsPinBoneEnabledInProfile(Copy), bEnabledBefore);
		TestEqual(TEXT("Editing the copy leaves the original alone"), IsPinBoneEnabledInProfile(Profile), !bEnabledBefore);
	}

	// growing the profile's op list moves no settings, so the controller keeps editing them
	const FRetargetOpProfile ExtraOpProfile = Profile.RetargetOpProfiles[0];
	Profile.RetargetOpProfiles.Add(ExtraOpProfile);
	Settings.bEnabled = bEnabledBefore;
	Raised = CaptureScriptErrors([&]() { Controller->SetSettings(Settings); });
	TestRaisedNothing(*this, TEXT("Editing through the controller after the op list grew raises nothing"), Raised);
	TestEqual(TEXT("The edit after the op list grew lands in the profile"), IsPinBoneEnabledInProfile(Profile), bEnabledBefore);

	// setting the profile to another one replaces the settings the controller edited, so the old controller refuses (get it again)
	Profile = Copy;
	Raised = CaptureScriptErrors([&]() { Controller->GetSettings(); });
	TestTrue(TEXT("The controller of a profile that was set to another one raises"), Raised.Contains(TEXT("GetSettings")) && Raised.Contains(TEXT("The op this controller edited is gone")));
	UIKRetargetPinBoneController* Again = Cast<UIKRetargetPinBoneController>(URetargetProfileLibrary::GetOpControllerFromRetargetProfile(Profile, OpName));
	TestTrue(TEXT("Getting the controller again after setting the profile gives a working one"), Again && Again != Controller);
	if (Again)
	{
		Raised = CaptureScriptErrors([&]() { Again->GetSettings(); });
		TestRaisedNothing(*this, TEXT("The controller got again raises nothing"), Raised);
	}

	// the controller of a profile that is gone refuses, as one from Python does (its profile is a temporary copy freed when the call returns);
	// the temporary is made from the asset, so its controller is its own and points only into it
	UIKRetargetPinBoneController* Gone = nullptr;
	{
		FRetargetProfile Temporary = URetargetProfileLibrary::CopyRetargetProfileFromRetargetAsset(Fixture.Retargeter.Get());
		Gone = Cast<UIKRetargetPinBoneController>(URetargetProfileLibrary::GetOpControllerFromRetargetProfile(Temporary, OpName));
	}
	if (!TestNotNull(TEXT("The temporary profile handed out a controller"), Gone))
	{
		return false;
	}
	Raised = CaptureScriptErrors([&]() { Gone->GetSettings(); });
	TestTrue(TEXT("Reading through the controller of a profile that is gone raises"), Raised.Contains(TEXT("GetSettings")) && Raised.Contains(TEXT("The op this controller edited is gone")));
	Raised = CaptureScriptErrors([&]() { Gone->SetSettings(Settings); });
	TestTrue(TEXT("Writing through the controller of a profile that is gone raises"), Raised.Contains(TEXT("SetSettings")) && Raised.Contains(TEXT("The op this controller edited is gone")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
