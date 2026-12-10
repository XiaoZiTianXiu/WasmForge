// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceEditorSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Editor.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "ISequencerModule.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequenceEditorTestScriptCall.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Modules/ModuleManager.h"
#include "Selection.h"
#include "Templates/SharedPointer.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::LevelSequenceEditor::Tests
{

/** A level sequence opened in the Level Sequence editor and closed again on destruction */
struct FOpenLevelSequence
{
	FOpenLevelSequence()
	{
		const FString PackagePath = FString::Printf(TEXT("/Game/Automation/LevelSequenceEditorViewportSelection/Sequence_%s"), *FGuid::NewGuid().ToString());
		Package.Reset(CreatePackage(*PackagePath));
		Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
		Sequence->Initialize();
		Package->SetDirtyFlag(false);
		bOpened = ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Sequence.Get());
	}

	~FOpenLevelSequence()
	{
		if (bOpened)
		{
			ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
		}

		Sequence->ClearFlags(RF_Public | RF_Standalone);
		Package->SetDirtyFlag(false);
	}

	TStrongObjectPtr<UPackage> Package;
	TStrongObjectPtr<ULevelSequence> Sequence;
	bool bOpened = false;
};

/**
 * A Sequencer on a transient level sequence with no editor host, so its host capabilities exclude viewport
 * selectability as the Cine Assembly schema window's do, closed again on destruction
 */
struct FUnhostedSequencer
{
	FUnhostedSequencer()
	{
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage()));
		Sequence->Initialize();

		FSequencerInitParams InitParams;
		InitParams.RootSequence = Sequence.Get();
		InitParams.PlaybackContext = GEditor->GetEditorWorldContext().World();
		InitParams.ViewParams.UniqueName = TEXT("LevelSequenceEditorViewportSelectionTest");
		Sequencer = FModuleManager::LoadModuleChecked<ISequencerModule>(TEXT("Sequencer")).CreateSequencer(InitParams);
	}

	~FUnhostedSequencer()
	{
		Sequencer->Close();
	}

	TStrongObjectPtr<ULevelSequence> Sequence;
	TSharedPtr<ISequencer> Sequencer;
};

} // namespace UE::LevelSequenceEditor::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorViewportSelectionLimitTests,
	TEXT("Sequencer.LevelSequenceEditor.ViewportSelection.Limit"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelSequenceEditorViewportSelectionLimitTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;

	ULevelSequenceEditorSubsystem* const Subsystem = GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	// The raise paths need the subsystem to find no Sequencer on any level sequence, which its Curve Editor lookup reports as null
	if (!Subsystem->GetCurveEditor())
	{
		const FString NoSequence(TEXT("No level sequence is open in Sequencer"));
		FScriptCall GetWithoutSequence(Subsystem, TEXT("IsViewportSelectionLimited"));
		TestTrue(TEXT("Reading raises without an open level sequence"), GetWithoutSequence.CallAndCaptureErrors().Contains(NoSequence));
		FScriptCall SetWithoutSequence(Subsystem, TEXT("SetViewportSelectionLimited"));
		SetWithoutSequence.Param<bool>(TEXT("bLimited")) = true;
		TestTrue(TEXT("Setting raises without an open level sequence"), SetWithoutSequence.CallAndCaptureErrors().Contains(NoSequence));

		// The subsystem addresses any Sequencer focused on a level sequence, including one whose host hides the toggle
		const FUnhostedSequencer Unhosted;
		const bool bWasLimited = Unhosted.Sequencer->IsViewportSelectionLimited();
		const FString NoSelectability(TEXT("does not support limiting viewport selection"));
		FScriptCall GetUnhosted(Subsystem, TEXT("IsViewportSelectionLimited"));
		TestTrue(TEXT("Reading raises when the host has no viewport selectability"), GetUnhosted.CallAndCaptureErrors().Contains(NoSelectability));
		FScriptCall SetUnhosted(Subsystem, TEXT("SetViewportSelectionLimited"));
		SetUnhosted.Param<bool>(TEXT("bLimited")) = !bWasLimited;
		TestTrue(TEXT("Setting raises when the host has no viewport selectability"), SetUnhosted.CallAndCaptureErrors().Contains(NoSelectability));
		TestEqual(TEXT("A rejected set leaves the state unchanged"), Unhosted.Sequencer->IsViewportSelectionLimited(), bWasLimited);
	}

	const FOpenLevelSequence Fixture;
	if (!TestTrue(TEXT("The sequence opens in the Level Sequence editor"), Fixture.bOpened))
	{
		return false;
	}

	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	if (!TestTrue(TEXT("The Level Sequence editor has a Sequencer"), Sequencer.IsValid()))
	{
		return false;
	}

	const bool bWasLimited = Subsystem->IsViewportSelectionLimited();
	TestEqual(TEXT("The subsystem reads the Sequencer's toggle"), bWasLimited, Sequencer->IsViewportSelectionLimited());

	// Enabling the limit deselects every actor the sequence does not bind, which with no bindings is the whole level selection
	TArray<AActor*> SelectedActors;
	GEditor->GetSelectedActors()->GetSelectedObjects<AActor>(SelectedActors);

	Subsystem->SetViewportSelectionLimited(!bWasLimited);
	TestEqual(TEXT("Limiting follows the set state"), Subsystem->IsViewportSelectionLimited(), !bWasLimited);
	TestEqual(TEXT("The Sequencer's toggle follows the set state"), Sequencer->IsViewportSelectionLimited(), !bWasLimited);
	Subsystem->SetViewportSelectionLimited(bWasLimited);
	TestEqual(TEXT("Limiting restored"), Subsystem->IsViewportSelectionLimited(), bWasLimited);

	for (AActor* const Actor : SelectedActors)
	{
		GEditor->SelectActor(Actor, true, false);
	}

	if (!SelectedActors.IsEmpty())
	{
		GEditor->NoteSelectionChange();
	}

	return true;
}

#endif
