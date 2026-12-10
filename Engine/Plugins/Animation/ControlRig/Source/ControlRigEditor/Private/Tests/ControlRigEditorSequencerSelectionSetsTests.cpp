// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sequencer/SelectionSets/SelectionSets.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ControlRigSequencerEditorLibrary.h"
#include "HAL/FileManager.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::ControlRigEditor::Tests
{
	static FFilePath MakeSelectionSetsTestFilePath(const FString& Path)
	{
		FFilePath FilePath;
		FilePath.FilePath = Path;
		return FilePath;
	}

	/** One selection set in the format ExportAsJsonString writes, holding a single control named Name. */
	static FString MakeSelectionSetsTestJson(const FGuid& Guid, const TCHAR* ItemName, const FName& Name)
	{
		return FString::Printf(TEXT("{\"sets\":[{\"item_name\":\"%s\",\"guid\":\"%s\",\"parent\":\"%s\",\"row\":0,\"column\":0,")
			TEXT("\"red\":1.0,\"green\":0.5,\"blue\":0.25,\"alpha\":1.0,\"children\":[],")
			TEXT("\"names\":[{\"name\":\"%s\",\"mirror_name\":\"%s\",\"type\":0,\"duplicates\":0}]}]}"),
			ItemName, *Guid.ToString(), *FGuid().ToString(), *Name.ToString(), *Name.ToString());
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSelectionSetsNoSequencerTest,
	"AI.ControlRigEditorSequencer.SelectionSets.NoSequencer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSelectionSetsNoSequencerTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;

	const UE::ControlRigEditor::Tests::FRestoreOpenSequence RestoreOpenSequence;
	ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
	TStrongObjectPtr<UAIESelectionSets> Sets(NewObject<UAIESelectionSets>());
	const FGuid Guid = FGuid::NewGuid();

	TestTrue(TEXT("CreateSetItemFromSelection requires Sequencer"), IsSingleError(CaptureScriptErrors([this, &Sets]()
		{
			TestFalse(TEXT("No set created"), Sets->CreateSetItemFromSelection().IsValid());
		}), TEXT("CreateSetItemFromSelection: No level sequence is open in Sequencer")));
	TestTrue(TEXT("LoadFromJsonString requires Sequencer"), IsSingleError(CaptureScriptErrors([&Sets, &Guid]()
		{
			Sets->LoadFromJsonString(MakeSelectionSetsTestJson(Guid, TEXT("Set"), TEXT("Control")));
		}), TEXT("LoadFromJsonString: No level sequence is open in Sequencer")));
	TestTrue(TEXT("DeleteAllSetItems requires Sequencer"), IsSingleError(CaptureScriptErrors([&Sets]() { Sets->DeleteAllSetItems(); }),
		TEXT("DeleteAllSetItems: No level sequence is open in Sequencer")));
	TestTrue(TEXT("KeyAll requires Sequencer"), IsSingleError(CaptureScriptErrors([&Sets, &Guid]() { Sets->KeyAll(Guid); }),
		TEXT("KeyAll: No level sequence is open in Sequencer")));
	TestTrue(TEXT("SelectItem requires Sequencer"), IsSingleError(CaptureScriptErrors([&Sets, &Guid]() { Sets->SelectItem(Guid, false, false, false); }),
		TEXT("SelectItem: No level sequence is open in Sequencer")));
	TestEqual(TEXT("No sets were added"), Sets->SelectionSets.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSelectionSetsNotFocusedTest,
	"AI.ControlRigEditorSequencer.SelectionSets.NotFocusedSequence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSelectionSetsNotFocusedTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;

	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid()))
	{
		return false;
	}
	TStrongObjectPtr<UAIESelectionSets> OtherSets(NewObject<UAIESelectionSets>());
	Fixture.ControlRig->SelectControl(Fixture.ControlName, true);
	TestTrue(TEXT("Sets that don't belong to the focused sequence are rejected"),
		IsSingleError(CaptureScriptErrors([&OtherSets]() { OtherSets->CreateSetItemFromSelection(); }),
		TEXT("CreateSetItemFromSelection: These selection sets do not belong to the level sequence focused in Sequencer")));
	TestEqual(TEXT("No set was added"), OtherSets->SelectionSets.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSelectionSetsUnknownIdTest,
	"AI.ControlRigEditorSequencer.SelectionSets.UnknownId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSelectionSetsUnknownIdTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;

	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid()))
	{
		return false;
	}
	UAIESelectionSets* Sets = UControlRigSequencerEditorLibrary::GetSelectionSets(true);
	if (!TestNotNull(TEXT("Selection sets"), Sets))
	{
		return false;
	}

	const FGuid Missing = FGuid::NewGuid();
	const TCHAR* Expected = TEXT("No selection set has the id");
	FText Name;
	FLinearColor Color;
	int32 Row = 0;
	TestTrue(TEXT("GetItemName"), IsSingleError(CaptureScriptErrors([Sets, &Missing, &Name]() { Sets->GetItemName(Missing, Name); }), Expected));
	TestTrue(TEXT("RenameSetItem"), IsSingleError(CaptureScriptErrors([Sets, &Missing]() { Sets->RenameSetItem(Missing, FText::FromString(TEXT("Name"))); }), Expected));
	TestTrue(TEXT("IsMultiAsset"), IsSingleError(CaptureScriptErrors([Sets, &Missing]() { Sets->IsMultiAsset(Missing); }), Expected));
	TestTrue(TEXT("GetItemColor"), IsSingleError(CaptureScriptErrors([Sets, &Missing, &Color]() { Sets->GetItemColor(Missing, Color); }), Expected));
	TestTrue(TEXT("SetItemColor"), IsSingleError(CaptureScriptErrors([Sets, &Missing]() { Sets->SetItemColor(Missing, FLinearColor::Red); }), Expected));
	TestTrue(TEXT("GetItemRow"), IsSingleError(CaptureScriptErrors([Sets, &Missing, &Row]() { Sets->GetItemRow(Missing, Row); }), Expected));
	TestTrue(TEXT("SetItemRow"), IsSingleError(CaptureScriptErrors([Sets, &Missing]() { Sets->SetItemRow(Missing, 0); }), Expected));
	TestTrue(TEXT("SelectItem"), IsSingleError(CaptureScriptErrors([Sets, &Missing]() { Sets->SelectItem(Missing, false, false, false); }), Expected));
	TestTrue(TEXT("CreateMirror"), IsSingleError(CaptureScriptErrors([Sets, &Missing]() { Sets->CreateMirror(Missing); }), Expected));
	TestTrue(TEXT("AddSelectionToSetItem"), IsSingleError(CaptureScriptErrors([Sets, &Missing]() { Sets->AddSelectionToSetItem(Missing); }), Expected));
	TestTrue(TEXT("RemoveSelectionFromSetItem"), IsSingleError(CaptureScriptErrors([Sets, &Missing]() { Sets->RemoveSelectionFromSetItem(Missing); }), Expected));
	TestTrue(TEXT("DeleteSetItem"), IsSingleError(CaptureScriptErrors([Sets, &Missing]() { Sets->DeleteSetItem(Missing); }), Expected));
	TestTrue(TEXT("KeyAll"), IsSingleError(CaptureScriptErrors([Sets, &Missing]() { Sets->KeyAll(Missing); }), Expected));
	if (GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName))
	{
		TestTrue(TEXT("ShowOrHideControls"), IsSingleError(CaptureScriptErrors([Sets, &Missing]() { Sets->ShowOrHideControls(Missing, true, false); }), Expected));
		TestTrue(TEXT("IsolateControls"), IsSingleError(CaptureScriptErrors([Sets, &Missing]() { Sets->IsolateControls(Missing); }), Expected));
		TestTrue(TEXT("ShowAllControls"), IsSingleError(CaptureScriptErrors([Sets, &Missing]() { Sets->ShowAllControls(Missing); }), Expected));
	}
	TestTrue(TEXT("SetActorAsActive rejects a null actor"), IsSingleError(CaptureScriptErrors([Sets]() { Sets->SetActorAsActive(nullptr, true); }),
		TEXT("SetActorAsActive: The actor is null")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSelectionSetsAnimationModeTest,
	"AI.ControlRigEditorSequencer.SelectionSets.AnimationModeRequired",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSelectionSetsAnimationModeTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;

	const FRestoreOpenSequence RestoreOpenSequence;
	if (GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName))
	{
		GLevelEditorModeTools().DeactivateMode(FControlRigEditMode::ModeName);
	}
	TStrongObjectPtr<UAIESelectionSets> Sets(NewObject<UAIESelectionSets>());
	const FGuid Guid = FGuid::NewGuid();
	const TCHAR* Expected = TEXT("Animation Mode is not active");
	TestTrue(TEXT("ShowOrHideControls"), IsSingleError(CaptureScriptErrors([&Sets, &Guid]() { Sets->ShowOrHideControls(Guid, false, false); }), Expected));
	TestTrue(TEXT("IsolateControls"), IsSingleError(CaptureScriptErrors([&Sets, &Guid]() { Sets->IsolateControls(Guid); }), Expected));
	TestTrue(TEXT("ShowAllControls"), IsSingleError(CaptureScriptErrors([&Sets, &Guid]() { Sets->ShowAllControls(Guid); }), Expected));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSelectionSetsRoundTripTest,
	"AI.ControlRigEditorSequencer.SelectionSets.RoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSelectionSetsRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;

	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid()))
	{
		return false;
	}
	UAIESelectionSets* Sets = UControlRigSequencerEditorLibrary::GetSelectionSets(true);
	if (!TestNotNull(TEXT("Selection sets"), Sets))
	{
		return false;
	}

	const FGuid Guid = FGuid::NewGuid();
	const FString TempFile = FPaths::Combine(FPaths::AutomationTransientDir(), FString::Printf(TEXT("SelectionSets_%s.json"), *FGuid::NewGuid().ToString()));
	ON_SCOPE_EXIT
	{
		IFileManager::Get().Delete(*TempFile);
	};

	TestTrue(TEXT("Load, query, edit, and export succeed"), CaptureScriptErrors([this, Sets, &Guid, &Fixture, &TempFile]()
		{
			TestTrue(TEXT("Loaded from string"), Sets->LoadFromJsonString(MakeSelectionSetsTestJson(Guid, TEXT("Arm"), Fixture.ControlName)));
			TestTrue(TEXT("Loaded set exists"), Sets->SelectionSets.Contains(Guid));

			FText Name;
			TestTrue(TEXT("Got name"), Sets->GetItemName(Guid, Name));
			TestEqual(TEXT("Name"), Name.ToString(), FString(TEXT("Arm")));
			TestTrue(TEXT("Renamed"), Sets->RenameSetItem(Guid, FText::FromString(TEXT("Left Arm"))));
			Sets->GetItemName(Guid, Name);
			TestEqual(TEXT("Spaces become underscores"), Name.ToString(), FString(TEXT("Left_Arm")));

			TestTrue(TEXT("Set color"), Sets->SetItemColor(Guid, FLinearColor::Green));
			FLinearColor Color;
			TestTrue(TEXT("Got color"), Sets->GetItemColor(Guid, Color));
			TestEqual(TEXT("Color"), Color, FLinearColor::Green);

			TArray<FGuid> Guids;
			Sets->GetItemGuids(FText::FromString(TEXT("Left_Arm")), Guids);
			TestTrue(TEXT("Found by name"), Guids.Num() == 1 && Guids[0] == Guid);
			TestFalse(TEXT("Single-asset set"), Sets->IsMultiAsset(Guid));

			FString Json;
			TestTrue(TEXT("Exported to string"), Sets->ExportAsJsonString(Json));
			TestTrue(TEXT("Export holds the set"), Json.Contains(TEXT("Left_Arm")));
			TestTrue(TEXT("Exported to file"), Sets->ExportAsJsonFile(MakeSelectionSetsTestFilePath(TempFile)));
			TestTrue(TEXT("Loaded from file"), Sets->LoadFromJsonFile(MakeSelectionSetsTestFilePath(TempFile)));

			const FGuid Mirror = Sets->CreateMirror(Guid);
			TestTrue(TEXT("Mirror created"), Mirror.IsValid() && Sets->SelectionSets.Contains(Mirror));
			TestTrue(TEXT("Deleted mirror"), Sets->DeleteSetItem(Mirror));
		}).IsEmpty());

	TestTrue(TEXT("RenameSetItem rejects an empty name"), IsSingleError(CaptureScriptErrors([Sets, &Guid]() { Sets->RenameSetItem(Guid, FText::GetEmpty()); }),
		TEXT("RenameSetItem: The selection set name cannot be empty")));
	TestTrue(TEXT("SetItemRow rejects a negative row"), IsSingleError(CaptureScriptErrors([Sets, &Guid]() { Sets->SetItemRow(Guid, -1); }),
		TEXT("SetItemRow: Row -1 is negative")));
	TestTrue(TEXT("LoadFromJsonString rejects invalid JSON"), IsSingleError(CaptureScriptErrors([Sets]() { Sets->LoadFromJsonString(TEXT("not json")); }),
		TEXT("LoadFromJsonString: The string is not valid selection sets JSON")));
	TestTrue(TEXT("LoadFromJsonFile rejects a missing file"), IsSingleError(CaptureScriptErrors([Sets, &TempFile]()
		{
			Sets->LoadFromJsonFile(MakeSelectionSetsTestFilePath(TempFile + TEXT(".missing")));
		}), TEXT("does not exist")));
	TestTrue(TEXT("ExportAsJsonFile rejects an empty path"), IsSingleError(CaptureScriptErrors([Sets]() { Sets->ExportAsJsonFile(FFilePath()); }),
		TEXT("ExportAsJsonFile: The file path is empty")));

	Fixture.ControlRig->ClearControlSelection();
	if (TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer())
	{
		Sequencer->EmptySelection();
	}
	TestTrue(TEXT("CreateSetItemFromSelection rejects an empty selection"), IsSingleError(CaptureScriptErrors([Sets]() { Sets->CreateSetItemFromSelection(); }),
		TEXT("CreateSetItemFromSelection: Nothing is selected in Sequencer")));
	TestTrue(TEXT("AddSelectionToSetItem rejects an empty selection"), IsSingleError(CaptureScriptErrors([Sets, &Guid]() { Sets->AddSelectionToSetItem(Guid); }),
		TEXT("AddSelectionToSetItem: Nothing is selected in Sequencer")));

	TestTrue(TEXT("Delete all succeeds"), CaptureScriptErrors([this, Sets]()
		{
			TestTrue(TEXT("Deleted all"), Sets->DeleteAllSetItems());
			TestEqual(TEXT("No sets remain"), Sets->SelectionSets.Num(), 0);
			TestFalse(TEXT("Nothing left to delete"), Sets->DeleteAllSetItems());
		}).IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
