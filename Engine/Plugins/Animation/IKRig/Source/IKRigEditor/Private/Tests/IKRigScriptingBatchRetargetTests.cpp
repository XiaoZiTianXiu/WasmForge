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
#include "Retargeter/RetargetOps/PinBoneOp.h"

#include "IKRigScriptingTestUtils.h"

// These tests cover a batch retarget that holds an animation which can only come out empty: a sequence with no frames, or one with no skeleton.
// The batch refuses the whole set before it duplicates anything and raises a script error that names each one, so every batch here stops
// before it writes an asset, and nothing is written to the project. The fixtures come from IKRigScriptingTestUtils.h, next to this file.

namespace UE::IKRigEditor::Tests
{
	// a sequence that has a skeleton but no animation data at all, so it has no frames to retarget
	inline UAnimSequence* MakeSequenceWithNoFrames(USkeleton* Skeleton)
	{
		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Sequence->SetSkeleton(Skeleton);
		return Sequence;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetRefusesEmptyAnimationsTest, "Animation.IKRig.Scripting.BatchRetarget.RefusesAndNamesAnimationsThatWouldComeOutEmpty", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetRefusesEmptyAnimationsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	// if the batch did duplicate an asset it would land in this mount, never in the project
	FScopedTestMount Mount;

	// a retargeter that can run: a pin bone op is always ready, with or without chains
	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}
	TestEqual(TEXT("A pin bone op was added"), Fixture.Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct()), 0);

	// the two ways a sequence comes out empty, and a sequence that retargets
	TStrongObjectPtr<UAnimSequence> NoFrames(MakeSequenceWithNoFrames(Fixture.Source.Skeleton.Get()));
	TStrongObjectPtr<UAnimSequence> NoSkeleton(MakeSequenceWithNoFrames(nullptr));
	TStrongObjectPtr<UAnimSequence> Good(MakeSequence(Fixture.Source.Skeleton.Get()));

	FIKRetargetBatchOperationInputs Inputs;
	Inputs.SourceMesh = Fixture.Source.Mesh.Get();
	Inputs.TargetMesh = Fixture.Target.Mesh.Get();
	Inputs.IKRetargetAsset = Fixture.Retargeter.Get();
	Inputs.TargetPath = TEXT("/IKRigScriptingTests");
	Inputs.bIncludeReferencedAssets = false;

	int32 NumResults = -1;
	auto RunBatchOn = [&](const TArray<UObject*>& Assets)
	{
		Inputs.AssetsToRetarget.Reset();
		for (UObject* Asset : Assets)
		{
			Inputs.AssetsToRetarget.Add(FAssetData(Asset));
		}
		return CaptureScriptErrors([&]() { NumResults = UIKRetargetBatchOperation::RunBatchRetarget(Inputs).Num(); });
	};

	// each one on its own is refused, returned as nothing, and named with the reason
	struct FEmptyCase
	{
		UAnimSequence* Sequence;
		const TCHAR* Reason;
	};
	const FEmptyCase Cases[] =
	{
		{ NoFrames.Get(), TEXT("has no frames") },
		{ NoSkeleton.Get(), TEXT("has no skeleton") },
	};
	for (const FEmptyCase& Case : Cases)
	{
		const FString Raised = RunBatchOn({ Case.Sequence });
		const FString Name = Case.Sequence->GetName();
		TestEqual(FString::Printf(TEXT("A batch of only %s returns nothing"), *Name), NumResults, 0);
		TestTrue(FString::Printf(TEXT("A batch of only %s raises a script error that names it"), *Name), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(Name));
		TestTrue(FString::Printf(TEXT("The script error for %s says why (%s)"), *Name, Case.Reason), Raised.Contains(Case.Reason));
	}

	// a sequence that would retarget does not get the batch through: the whole set is refused before anything is duplicated, and only the
	// empty ones are named
	const FString Raised = RunBatchOn({ Good.Get(), NoFrames.Get(), NoSkeleton.Get() });
	TestEqual(TEXT("A batch with a good sequence and empty ones returns nothing"), NumResults, 0);
	TestTrue(TEXT("A batch with a good sequence and empty ones says nothing was retargeted"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(TEXT("Nothing was retargeted")));
	TestTrue(TEXT("The script error names the sequence with no frames"), Raised.Contains(NoFrames->GetName()));
	TestTrue(TEXT("The script error names the sequence with no skeleton"), Raised.Contains(NoSkeleton->GetName()));
	TestFalse(TEXT("The script error does not name the sequence that would retarget"), Raised.Contains(Good->GetName()));

	// the empty ones are named even when no retargeter was given, instead of only being told that nothing was retargeted
	Inputs.IKRetargetAsset = nullptr;
	const FString RaisedWithoutRetargeter = RunBatchOn({ NoFrames.Get() });
	TestEqual(TEXT("A batch of an empty sequence and no retargeter returns nothing"), NumResults, 0);
	TestTrue(TEXT("A batch of an empty sequence and no retargeter names it"), RaisedWithoutRetargeter.Contains(TEXT("RunBatchRetarget")) && RaisedWithoutRetargeter.Contains(NoFrames->GetName()) && RaisedWithoutRetargeter.Contains(TEXT("has no frames")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigBatchRetargetEmptyBeforeBlockerTest, "Animation.IKRig.Scripting.BatchRetarget.EmptyAnimationsAreNamedBeforeTheRetargeterIsChecked", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigBatchRetargetEmptyBeforeBlockerTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);

	// if the batch did duplicate an asset it would land in this mount, never in the project
	FScopedTestMount Mount;

	// a retargeter that cannot run, since it has no ops
	FTestRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// an Animation Blueprint needs no retargeter that can run, and an empty sequence: the sequence is what stops the batch, so the script error
	// names it instead of blaming the retargeter
	TStrongObjectPtr<UAnimBlueprint> Blueprint(MakeAnimBlueprint(Fixture.Source.Skeleton.Get()));
	if (!TestNotNull(TEXT("A compiled Animation Blueprint"), Blueprint.Get()) || !TestNotNull(TEXT("It has a generated class"), Blueprint->GetAnimBlueprintGeneratedClass()))
	{
		return false;
	}
	TStrongObjectPtr<UAnimSequence> NoFrames(MakeSequenceWithNoFrames(Fixture.Source.Skeleton.Get()));

	FIKRetargetBatchOperationInputs Inputs;
	Inputs.AssetsToRetarget.Add(FAssetData(Blueprint.Get()));
	Inputs.AssetsToRetarget.Add(FAssetData(NoFrames.Get()));
	Inputs.SourceMesh = Fixture.Source.Mesh.Get();
	Inputs.TargetMesh = Fixture.Target.Mesh.Get();
	Inputs.IKRetargetAsset = Fixture.Retargeter.Get();
	Inputs.TargetPath = TEXT("/IKRigScriptingTests");

	int32 NumResults = -1;
	const FString Raised = CaptureScriptErrors([&]() { NumResults = UIKRetargetBatchOperation::RunBatchRetarget(Inputs).Num(); });
	TestEqual(TEXT("A batch with an Animation Blueprint and an empty sequence returns nothing"), NumResults, 0);
	TestTrue(TEXT("The script error names the empty sequence"), Raised.Contains(TEXT("RunBatchRetarget")) && Raised.Contains(NoFrames->GetName()) && Raised.Contains(TEXT("has no frames")));
	TestFalse(TEXT("The script error does not blame the retargeter"), Raised.Contains(TEXT("cannot retarget anything")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
