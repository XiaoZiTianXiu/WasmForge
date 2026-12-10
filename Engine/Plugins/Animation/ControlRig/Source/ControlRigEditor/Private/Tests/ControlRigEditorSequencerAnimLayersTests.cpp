// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sequencer/AnimLayers/AnimLayers.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ControlRigSequencerEditorLibrary.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAnimLayersNoSequencerTest,
	"AI.ControlRigEditorSequencer.AnimLayers.NoSequencer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAnimLayersNoSequencerTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;

	const UE::ControlRigEditor::Tests::FRestoreOpenSequence RestoreOpenSequence;
	ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
	TStrongObjectPtr<UAnimLayer> Layer(NewObject<UAnimLayer>());

	TestTrue(TEXT("SetWeight requires Sequencer"), IsSingleError(CaptureScriptErrors([&Layer]() { Layer->SetWeight(0.5); }),
		TEXT("SetWeight: No level sequence is open in Sequencer")));
	TestTrue(TEXT("SelectWeightChannel requires Sequencer"), IsSingleError(CaptureScriptErrors([&Layer]() { Layer->SelectWeightChannel(true); }),
		TEXT("SelectWeightChannel: No level sequence is open in Sequencer")));
	TestTrue(TEXT("AddSelectedInSequencer requires Sequencer"), IsSingleError(CaptureScriptErrors([this, &Layer]()
		{
			TestFalse(TEXT("Nothing added"), Layer->AddSelectedInSequencer());
		}), TEXT("AddSelectedInSequencer: No level sequence is open in Sequencer")));
	TestTrue(TEXT("RemoveSelectedInSequencer requires Sequencer"), IsSingleError(CaptureScriptErrors([this, &Layer]()
		{
			TestFalse(TEXT("Nothing removed"), Layer->RemoveSelectedInSequencer());
		}), TEXT("RemoveSelectedInSequencer: No level sequence is open in Sequencer")));

	TestTrue(TEXT("GetWeight returns the cached weight without Sequencer"), CaptureScriptErrors([this, &Layer]()
		{
			TestEqual(TEXT("Default weight"), Layer->GetWeight(), 1.0);
		}).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAnimLayersValidationTest,
	"AI.ControlRigEditorSequencer.AnimLayers.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAnimLayersValidationTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;

	TStrongObjectPtr<UAnimLayer> Layer(NewObject<UAnimLayer>());
	Layer->SetName(FText::FromString(TEXT("Original")));

	TestTrue(TEXT("SetName rejects an empty name"), IsSingleError(CaptureScriptErrors([&Layer]() { Layer->SetName(FText::GetEmpty()); }),
		TEXT("SetName: The anim layer name cannot be empty")));
	TestEqual(TEXT("Name is unchanged"), Layer->GetName().ToString(), FString(TEXT("Original")));

	TestTrue(TEXT("SetType rejects an invalid type"), IsSingleError(CaptureScriptErrors([&Layer]() { Layer->SetType(static_cast<EAnimLayerType>(7)); }),
		TEXT("is not a valid anim layer type")));
	TestTrue(TEXT("SetType rejects Base on a layer that is not the Base layer"), IsSingleError(CaptureScriptErrors([&Layer]() { Layer->SetType(EAnimLayerType::Base); }),
		TEXT("SetType: Only the Base layer can have the Base type")));

	TestTrue(TEXT("SetSelected rejects an empty layer"), IsSingleError(CaptureScriptErrors([&Layer]() { Layer->SetSelected(true, true); }),
		TEXT("SetSelected: The anim layer has no controls or objects")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAnimLayersBaseLayerTest,
	"AI.ControlRigEditorSequencer.AnimLayers.BaseLayer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAnimLayersBaseLayerTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;

	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid()))
	{
		return false;
	}

	const TArray<UAnimLayer*> Layers = UControlRigSequencerEditorLibrary::GetAnimLayers(true);
	if (!TestTrue(TEXT("Base layer exists"), Layers.Num() > 0 && Layers[0] != nullptr))
	{
		return false;
	}
	UAnimLayer* BaseLayer = Layers[0];
	TestTrue(TEXT("Base layer type"), BaseLayer->GetType() == EAnimLayerType::Base);

	TestTrue(TEXT("The Base layer's type cannot be changed"), IsSingleError(CaptureScriptErrors([BaseLayer]() { BaseLayer->SetType(EAnimLayerType::Additive); }),
		TEXT("SetType: The Base layer's type cannot be changed")));
	TestTrue(TEXT("Base layer type is unchanged"), BaseLayer->GetType() == EAnimLayerType::Base);

	Fixture.ControlRig->SelectControl(Fixture.ControlName, true);
	TestTrue(TEXT("Items cannot be removed from the Base layer"), IsSingleError(CaptureScriptErrors([BaseLayer]() { BaseLayer->RemoveSelectedInSequencer(); }),
		TEXT("RemoveSelectedInSequencer: Items cannot be removed from the Base layer")));

	TestTrue(TEXT("State setters succeed on the Base layer"), CaptureScriptErrors([this, BaseLayer]()
		{
			BaseLayer->SetName(FText::FromString(TEXT("Base_Renamed")));
			TestEqual(TEXT("Renamed"), BaseLayer->GetName().ToString(), FString(TEXT("Base_Renamed")));
			BaseLayer->SetLock(true);
			TestTrue(TEXT("Locked"), BaseLayer->GetLock());
			BaseLayer->SetLock(false);
			TestFalse(TEXT("Unlocked"), BaseLayer->GetLock());
			BaseLayer->SetActive(false);
			TestFalse(TEXT("Muted"), BaseLayer->GetActive());
			BaseLayer->SetActive(true);
			TestTrue(TEXT("Unmuted"), BaseLayer->GetActive());
			BaseLayer->SelectWeightChannel(true);
		}).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAnimLayersAddedLayerTest,
	"AI.ControlRigEditorSequencer.AnimLayers.AddedLayer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAnimLayersAddedLayerTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;

	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid()))
	{
		return false;
	}

	UControlRigSequencerEditorLibrary::GetAnimLayers(true);
	Fixture.ControlRig->SelectControl(Fixture.ControlName, true);
	const int32 NewIndex = UControlRigSequencerEditorLibrary::AddAnimLayerFromSelection();
	const TArray<UAnimLayer*> Layers = UControlRigSequencerEditorLibrary::GetAnimLayers(false);
	if (!TestTrue(TEXT("A layer was added from the selected control"), Layers.IsValidIndex(NewIndex) && NewIndex > 0 && Layers[NewIndex] != nullptr))
	{
		return false;
	}
	UAnimLayer* Layer = Layers[NewIndex];

	TestTrue(TEXT("Type, weight, and selection setters succeed"), CaptureScriptErrors([this, Layer, &Fixture]()
		{
			Layer->SetType(EAnimLayerType::Override);
			TestTrue(TEXT("Override"), Layer->GetType() == EAnimLayerType::Override);
			Layer->SetType(EAnimLayerType::Additive);
			TestTrue(TEXT("Additive"), Layer->GetType() == EAnimLayerType::Additive);
			Layer->SetWeight(0.25);
			TestEqual(TEXT("Weight"), Layer->GetWeight(), 0.25, static_cast<double>(UE_KINDA_SMALL_NUMBER));
			Layer->SetKeyed();
			TestTrue(TEXT("Keyed"), Layer->GetKeyed() == ECheckBoxState::Checked);
			Layer->SetSelected(true, true);
			TestTrue(TEXT("Layer control is selected"), Fixture.ControlRig->IsControlSelected(Fixture.ControlName));
			TestFalse(TEXT("Adding an already-added control adds nothing"), Layer->AddSelectedInSequencer());
		}).IsEmpty());

	TestTrue(TEXT("Base type is rejected on an added layer"), IsSingleError(CaptureScriptErrors([Layer]() { Layer->SetType(EAnimLayerType::Base); }),
		TEXT("SetType: Only the Base layer can have the Base type")));
	TestTrue(TEXT("Type is unchanged"), Layer->GetType() == EAnimLayerType::Additive);

	Fixture.ControlRig->ClearControlSelection();
	if (TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer())
	{
		Sequencer->EmptySelection();
	}
	TestTrue(TEXT("AddSelectedInSequencer rejects an empty selection"), IsSingleError(CaptureScriptErrors([Layer]() { Layer->AddSelectedInSequencer(); }),
		TEXT("AddSelectedInSequencer: Nothing is selected in Sequencer")));
	TestTrue(TEXT("RemoveSelectedInSequencer rejects an empty selection"), IsSingleError(CaptureScriptErrors([Layer]() { Layer->RemoveSelectedInSequencer(); }),
		TEXT("RemoveSelectedInSequencer: Nothing is selected in Sequencer")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
