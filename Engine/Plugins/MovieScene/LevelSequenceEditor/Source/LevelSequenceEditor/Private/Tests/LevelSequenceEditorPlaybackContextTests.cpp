// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AnyOf.h"
#include "Editor.h"
#include "Engine/World.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequenceEditorSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorPlaybackContextTests,
	"AI.Sequencer.LevelSequenceEditorTools.PlaybackContext",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorPlaybackContextTests::RunTest(const FString& Parameters)
{
	ULevelSequenceEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>() : nullptr;
	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem) || !TestNotNull(TEXT("Asset editor subsystem"), AssetEditorSubsystem)
		|| !TestNotNull(TEXT("Editor world"), EditorWorld))
	{
		return false;
	}

	// The subsystem acts on the first open level sequence editor, so this test needs to own the only one.
	for (const UObject* EditedAsset : AssetEditorSubsystem->GetAllEditedAssets())
	{
		if (EditedAsset && EditedAsset->IsA<ULevelSequence>())
		{
			AddError(FString::Printf(TEXT("Close the level sequence editor for '%s' before running this test"), *EditedAsset->GetPathName()));
			return false;
		}
	}

	UPackage* Package = CreatePackage(TEXT("/Temp/LevelSequenceEditorPlaybackContextTests/TestSequence"));
	TStrongObjectPtr<ULevelSequence> LevelSequence(NewObject<ULevelSequence>(Package, MakeUniqueObjectName(Package, ULevelSequence::StaticClass(), TEXT("TestSequence")), RF_Public | RF_Transactional));
	LevelSequence->Initialize();
	TStrongObjectPtr<ULevelSequence> OtherSequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	OtherSequence->Initialize();

	ALevelSequenceActor* PreviewActor = nullptr;
	ALevelSequenceActor* OtherActor = nullptr;
	ON_SCOPE_EXIT
	{
		AssetEditorSubsystem->CloseAllEditorsForAsset(LevelSequence.Get());
		for (ALevelSequenceActor* Actor : { PreviewActor, OtherActor })
		{
			if (IsValid(Actor))
			{
				EditorWorld->DestroyActor(Actor);
			}
		}
		LevelSequence->ClearFlags(RF_Public);
		Package->SetDirtyFlag(false);
	};

	ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(LevelSequence.Get());

	auto HasOption = [](const TArray<FLevelSequencePlaybackContextOption>& Options, const UWorld* World, const AActor* Client)
	{
		return Algo::AnyOf(Options, [World, Client](const FLevelSequencePlaybackContextOption& Option) { return Option.World == World && Option.Client == Client; });
	};

	// Without an actor that can preview the sequence, the editor world is offered on its own.
	TArray<FLevelSequencePlaybackContextOption> Options = Subsystem->GetPlaybackContextOptions();
	TestTrue(TEXT("The editor world is offered with no client"), HasOption(Options, EditorWorld, nullptr));
	TestTrue(TEXT("Every option has a description"), !Options.IsEmpty() && !Algo::AnyOf(Options, [](const FLevelSequencePlaybackContextOption& Option) { return Option.Description.IsEmpty(); }));
	TestEqual(TEXT("The editor evaluates in the editor world"), Subsystem->GetPlaybackContext().World.Get(), EditorWorld);

	// A Level Sequence Actor playing this sequence becomes the editor world's option; one playing another sequence does not.
	PreviewActor = EditorWorld->SpawnActor<ALevelSequenceActor>();
	PreviewActor->SetSequence(LevelSequence.Get());
	OtherActor = EditorWorld->SpawnActor<ALevelSequenceActor>();
	OtherActor->SetSequence(OtherSequence.Get());

	Options = Subsystem->GetPlaybackContextOptions();
	TestTrue(TEXT("The previewing actor is offered"), HasOption(Options, EditorWorld, PreviewActor));
	TestFalse(TEXT("The world is not offered without the actor once one can preview"), HasOption(Options, EditorWorld, nullptr));
	TestFalse(TEXT("An actor playing another sequence is not offered"), HasOption(Options, EditorWorld, OtherActor));

	Subsystem->SetPlaybackContext(EditorWorld, PreviewActor);
	const FLevelSequencePlaybackContextOption Current = Subsystem->GetPlaybackContext();
	TestEqual(TEXT("The chosen world is current"), Current.World.Get(), EditorWorld);
	TestEqual(TEXT("The chosen client is current"), Current.Client.Get(), static_cast<AActor*>(PreviewActor));

	Subsystem->ResetPlaybackContext();
	TestEqual(TEXT("Resetting chooses the editor world again"), Subsystem->GetPlaybackContext().World.Get(), EditorWorld);

	// Each rejection below logs its script message followed by an empty script call stack.
	AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, 3);

	AddExpectedErrorPlain(TEXT("A world is required"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetPlaybackContext(nullptr);

	AddExpectedErrorPlain(TEXT("cannot preview the sequence"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->SetPlaybackContext(EditorWorld, OtherActor);
	TestEqual(TEXT("A rejected client leaves the context unchanged"), Subsystem->GetPlaybackContext().World.Get(), EditorWorld);

	AssetEditorSubsystem->CloseAllEditorsForAsset(LevelSequence.Get());
	AddExpectedErrorPlain(TEXT("No Level Sequence editor is open"), EAutomationExpectedErrorFlags::Contains, 1);
	TestNull(TEXT("With no editor open there is no context"), Subsystem->GetPlaybackContext().World.Get());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
