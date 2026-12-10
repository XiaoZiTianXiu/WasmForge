// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/RetargetOps/AlignPoleVectorOp.h"

#include "IKRigScriptingTestUtils.h"

// The Align Pole Vector op's IK Rig needs the op's chains rebuilt when it changes, which SetSettings does not do, so SetSettings keeps the op's
// IK Rig and names it, as it does for the Stretch Chain and Run IK Rig ops
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetAlignPoleVectorKeepsItsIKRigTest, "Animation.IKRig.Scripting.OpControllers.AlignPoleVectorSetSettingsKeepsItsIKRig", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetAlignPoleVectorKeepsItsIKRigTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	AddExpectedMessagePlain(TEXT("SetSettings: "), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

	FAlignableRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}

	// add the op under the parent the add op menu puts it under, if it has one
	const FString OpType = FIKRetargetAlignPoleVectorOp::StaticStruct()->GetPathName();
	FName ParentName = NAME_None;
	for (const FIKRetargetOpTypeInfo& Info : Controller->GetRetargetOpTypes())
	{
		if (Info.OpType != OpType || Info.ParentOpType.IsEmpty())
		{
			continue;
		}
		for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps() && ParentName.IsNone(); ++OpIndex)
		{
			if (Controller->GetOpTypeByName(Controller->GetOpName(OpIndex)) == Info.ParentOpType)
			{
				ParentName = Controller->GetOpName(OpIndex);
			}
		}
	}
	const int32 OpIndex = Controller->AddRetargetOp(FIKRetargetAlignPoleVectorOp::StaticStruct(), ParentName);
	UIKRetargetAlignPoleVectorController* AlignPoleVector = OpIndex == INDEX_NONE ? nullptr : Cast<UIKRetargetAlignPoleVectorController>(Controller->GetOpController(OpIndex));
	if (!TestNotNull(TEXT("Align Pole Vector op controller"), AlignPoleVector) || !AlignPoleVector)
	{
		return false;
	}

	// the op's chains come from its IK Rig, the retargeter's target IK Rig, which has a Spine and a Leg chain
	const UIKRigDefinition* IKRigBefore = AlignPoleVector->GetSettings().IKRigAsset;
	TArray<FName> ChainsBefore;
	const TArray<FRetargetPoleVectorSettings> ChainSettingsBefore = AlignPoleVector->GetSettings().ChainsToAlign;
	for (const FRetargetPoleVectorSettings& Chain : ChainSettingsBefore)
	{
		ChainsBefore.Add(Chain.TargetChainName);
	}
	TestTrue(TEXT("The op starts on the retargeter's target IK Rig"), IKRigBefore == Fixture.Target.IKRig.Get());
	TestTrue(TEXT("The op starts with the target IK Rig's chains"), ChainsBefore.Contains(TEXT("Spine")) && ChainsBefore.Contains(TEXT("Leg")));

	// ask for another target IK Rig, one with no chains, and a different alpha
	FTestCharacter Other;
	const double RequestedAlpha = 0.25;
	FIKRetargetAlignPoleVectorOpSettings Settings = AlignPoleVector->GetSettings();
	Settings.IKRigAsset = Other.IKRig.Get();
	Settings.Alpha = RequestedAlpha;
	const FString Raised = CaptureScriptErrors([&]() { AlignPoleVector->SetSettings(Settings); });
	TestTrue(TEXT("Align Pole Vector SetSettings names the IK Rig it did not change"), Raised.Contains(TEXT("IKRigAsset")));
	TestTrue(TEXT("Align Pole Vector SetSettings leaves its IK Rig"), AlignPoleVector->GetSettings().IKRigAsset == IKRigBefore);
	TArray<FName> ChainsAfter;
	const TArray<FRetargetPoleVectorSettings> ChainSettingsAfter = AlignPoleVector->GetSettings().ChainsToAlign;
	for (const FRetargetPoleVectorSettings& Chain : ChainSettingsAfter)
	{
		ChainsAfter.Add(Chain.TargetChainName);
	}
	TestTrue(TEXT("Align Pole Vector SetSettings leaves its chains"), ChainsAfter == ChainsBefore);
	TestEqual(TEXT("Align Pole Vector SetSettings still applies the other settings"), AlignPoleVector->GetSettings().Alpha, RequestedAlpha);

	// settings that keep the IK Rig apply without a script error
	FIKRetargetAlignPoleVectorOpSettings KeepRig = AlignPoleVector->GetSettings();
	KeepRig.Alpha = 0.75;
	const FString RaisedKeepingRig = CaptureScriptErrors([&]() { AlignPoleVector->SetSettings(KeepRig); });
	TestRaisedNothing(*this, TEXT("Align Pole Vector SetSettings that keeps the IK Rig raises nothing"), RaisedKeepingRig);
	TestEqual(TEXT("Align Pole Vector SetSettings that keeps the IK Rig applies the settings"), AlignPoleVector->GetSettings().Alpha, 0.75);

	// SetIKRig changes the op's IK Rig, as the editor's Assign IK Rig does. That IK Rig has no chains, so there is no valid chain mapping and,
	// as in the editor, the op keeps its chain settings until an IK Rig with a valid mapping is assigned; changing back keeps them
	const FString RaisedSetIKRig = CaptureScriptErrors([&]() { AlignPoleVector->SetIKRig(Other.IKRig.Get()); });
	TestRaisedNothing(*this, TEXT("Align Pole Vector SetIKRig raises nothing"), RaisedSetIKRig);
	TestTrue(TEXT("Align Pole Vector SetIKRig changes the op's IK Rig"), AlignPoleVector->GetSettings().IKRigAsset == Other.IKRig.Get());
	const FString RaisedSetIKRigBack = CaptureScriptErrors([&]() { AlignPoleVector->SetIKRig(Fixture.Target.IKRig.Get()); });
	TestRaisedNothing(*this, TEXT("Align Pole Vector SetIKRig back to the target IK Rig raises nothing"), RaisedSetIKRigBack);
	TestTrue(TEXT("Align Pole Vector SetIKRig changes the op's IK Rig back"), AlignPoleVector->GetSettings().IKRigAsset == Fixture.Target.IKRig.Get());
	TArray<FName> ChainsRestored;
	for (const FRetargetPoleVectorSettings& Chain : AlignPoleVector->GetSettings().ChainsToAlign)
	{
		ChainsRestored.Add(Chain.TargetChainName);
	}
	TestTrue(TEXT("Align Pole Vector SetIKRig back to the target IK Rig restores its chains"), ChainsRestored.Contains(TEXT("Spine")) && ChainsRestored.Contains(TEXT("Leg")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
