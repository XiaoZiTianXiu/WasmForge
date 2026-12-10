// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/Actor.h"
#include "IMovieSceneObjectSpawner.h"
#include "ILevelSequenceEditorToolkit.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequenceEditorSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "MovieSceneCommonHelpers.h"
#include "MovieSceneBindingProxy.h"
#include "MovieScenePossessable.h"
#include "MovieSceneSpawnable.h"
#include "MovieSceneSpawnRegister.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::LevelSequenceEditor::Tests
{
	FGuid AddStaticMeshSpawnable(ISequencer& Sequencer, UMovieScene& MovieScene)
	{
		TValueOrError<FNewSpawnable, FText> NewSpawnable =
			Sequencer.GetSpawnRegister().CreateNewSpawnableType(*AStaticMeshActor::StaticClass(), MovieScene, nullptr);
		if (!NewSpawnable.IsValid() || !NewSpawnable.GetValue().ObjectTemplate)
		{
			return FGuid();
		}
		return MovieScene.AddSpawnable(NewSpawnable.GetValue().Name, *NewSpawnable.GetValue().ObjectTemplate);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorChangeTemplateClassTests,
	"AI.Sequencer.LevelSequenceEditorTools.ChangeActorTemplateClass",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorChangeTemplateClassTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;

	if (GEditor == nullptr || GEditor->Trans == nullptr)
	{
		AddError(TEXT("The editor and its transaction buffer are required"));
		return false;
	}

	UPackage* Package = CreatePackage(TEXT("/Temp/LevelSequenceEditorChangeTemplateClassTests/TestSequence"));
	const FName SequenceName = MakeUniqueObjectName(Package, ULevelSequence::StaticClass(), TEXT("TestSequence"));
	TStrongObjectPtr<ULevelSequence> LevelSequence(NewObject<ULevelSequence>(Package, SequenceName, RF_Public | RF_Transactional));
	LevelSequence->Initialize();
	UMovieScene* MovieScene = LevelSequence->GetMovieScene();
	MovieScene->SetPlaybackRange(0, 120);

	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (AssetEditorSubsystem == nullptr)
	{
		AddError(TEXT("The asset editor subsystem is required"));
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

	ON_SCOPE_EXIT
	{
		AssetEditorSubsystem->CloseAllEditorsForAsset(LevelSequence.Get());
		LevelSequence->ClearFlags(RF_Public | RF_Standalone);
		Package->SetDirtyFlag(false);
	};

	ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(LevelSequence.Get());
	Package->SetDirtyFlag(false);

	ULevelSequenceEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>();
	IAssetEditorInstance* AssetEditor = AssetEditorSubsystem->FindEditorForAsset(LevelSequence.Get(), false);
	if (Subsystem == nullptr || AssetEditor == nullptr)
	{
		AddError(TEXT("The level sequence subsystem and sequence editor are required"));
		return false;
	}
	if (!TestEqual(TEXT("Asset editor kind"), AssetEditor->GetEditorName(), FName(TEXT("LevelSequenceEditor"))))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = static_cast<ILevelSequenceEditorToolkit*>(AssetEditor)->GetSequencer();
	if (!TestTrue(TEXT("Sequencer is open"), Sequencer.IsValid()))
	{
		return false;
	}
	const TSharedRef<const UE::MovieScene::FSharedPlaybackState> PlaybackState = Sequencer->GetSharedPlaybackState();

	// Each of the two rejections below logs its script message followed by an empty script call stack.
	AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, 2);

	// A null class is rejected with a script error, without touching the template.
	{
		const FGuid SpawnableID = AddStaticMeshSpawnable(*Sequencer, *MovieScene);
		if (!TestTrue(TEXT("Spawnable created"), SpawnableID.IsValid()))
		{
			return false;
		}
		UObject* PreviousTemplate = MovieSceneHelpers::GetObjectTemplate(LevelSequence.Get(), SpawnableID, PlaybackState);
		TestNotNull(TEXT("Spawnable has a template"), PreviousTemplate);

		AddExpectedErrorPlain(TEXT("An actor template class is required"), EAutomationExpectedErrorFlags::Contains, 1);
		const bool bChanged = Subsystem->ChangeActorTemplateClass(FMovieSceneBindingProxy(SpawnableID, LevelSequence.Get()), nullptr);
		TestFalse(TEXT("Null class is rejected"), bChanged);
		TestEqual(TEXT("Null class leaves the template unchanged"),
			MovieSceneHelpers::GetObjectTemplate(LevelSequence.Get(), SpawnableID, PlaybackState), PreviousTemplate);
	}

	// A binding from a sequence other than the focused one is rejected with a script error.
	{
		const FGuid SpawnableID = AddStaticMeshSpawnable(*Sequencer, *MovieScene);
		if (!TestTrue(TEXT("Spawnable created"), SpawnableID.IsValid()))
		{
			return false;
		}
		UObject* PreviousTemplate = MovieSceneHelpers::GetObjectTemplate(LevelSequence.Get(), SpawnableID, PlaybackState);
		TStrongObjectPtr<ULevelSequence> OtherSequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
		OtherSequence->Initialize();

		AddExpectedErrorPlain(TEXT("The binding must belong to the focused level sequence"), EAutomationExpectedErrorFlags::Contains, 1);
		const bool bChanged = Subsystem->ChangeActorTemplateClass(FMovieSceneBindingProxy(SpawnableID, OtherSequence.Get()), ACameraActor::StaticClass());
		TestFalse(TEXT("Binding from another sequence is rejected"), bChanged);
		TestEqual(TEXT("Focused sequence template is unchanged"),
			MovieSceneHelpers::GetObjectTemplate(LevelSequence.Get(), SpawnableID, PlaybackState), PreviousTemplate);
	}

	// A possessable cannot hold a template and is left untouched.
	{
		const FGuid PossessableID = MovieScene->AddPossessable(TEXT("Actor"), AActor::StaticClass());
		const FMovieScenePossessable* Possessable = MovieScene->FindPossessable(PossessableID);
		if (Possessable == nullptr)
		{
			AddError(TEXT("Possessable was not created"));
			return false;
		}
		const UClass* PreviousClass = Possessable->GetPossessedObjectClass();
		const int32 PreviousQueueLength = GEditor->Trans->GetQueueLength();
		Package->SetDirtyFlag(false);

		const bool bChanged = Subsystem->ChangeActorTemplateClass(FMovieSceneBindingProxy(PossessableID, LevelSequence.Get()), ACameraActor::StaticClass());
		TestFalse(TEXT("Possessable is rejected"), bChanged);
		TestEqual(TEXT("Possessable class is unchanged"), Possessable->GetPossessedObjectClass(), PreviousClass);
		TestFalse(TEXT("Package is not dirtied"), Package->IsDirty());
		TestEqual(TEXT("Undo buffer is unchanged"), GEditor->Trans->GetQueueLength(), PreviousQueueLength);
	}

	// A spawnable with a template is replaced by a template of the requested class.
	{
		const FGuid SpawnableID = AddStaticMeshSpawnable(*Sequencer, *MovieScene);
		if (!TestTrue(TEXT("Spawnable created"), SpawnableID.IsValid()))
		{
			return false;
		}
		UObject* PreviousTemplate = MovieSceneHelpers::GetObjectTemplate(LevelSequence.Get(), SpawnableID, PlaybackState);
		Package->SetDirtyFlag(false);

		const bool bChanged = Subsystem->ChangeActorTemplateClass(FMovieSceneBindingProxy(SpawnableID, LevelSequence.Get()), ACameraActor::StaticClass());
		TestTrue(TEXT("Spawnable class change succeeds"), bChanged);
		TestTrue(TEXT("Spawnable class change dirties the package"), Package->IsDirty());
		UObject* CurrentTemplate = MovieSceneHelpers::GetObjectTemplate(LevelSequence.Get(), SpawnableID, PlaybackState);
		TestNotNull(TEXT("Spawnable still has a template"), CurrentTemplate);
		TestNotEqual(TEXT("Template object was replaced"), CurrentTemplate, PreviousTemplate);
		TestTrue(TEXT("Template is the requested class"), CurrentTemplate && CurrentTemplate->IsA<ACameraActor>());
	}

	// A spawnable whose template is empty is repaired with a template of the requested class.
	{
		const FGuid SpawnableID = AddStaticMeshSpawnable(*Sequencer, *MovieScene);
		FMovieSceneSpawnable* Spawnable = MovieScene->FindSpawnable(SpawnableID);
		if (Spawnable == nullptr)
		{
			AddError(TEXT("Spawnable was not created"));
			return false;
		}
		Spawnable->SetObjectTemplate(nullptr);
		TestNull(TEXT("Template is empty"), MovieSceneHelpers::GetObjectTemplate(LevelSequence.Get(), SpawnableID, PlaybackState));

		const bool bChanged = Subsystem->ChangeActorTemplateClass(FMovieSceneBindingProxy(SpawnableID, LevelSequence.Get()), ACameraActor::StaticClass());
		TestTrue(TEXT("Empty spawnable template is repaired"), bChanged);
		UObject* CurrentTemplate = MovieSceneHelpers::GetObjectTemplate(LevelSequence.Get(), SpawnableID, PlaybackState);
		TestNotNull(TEXT("Template is now set"), CurrentTemplate);
		TestTrue(TEXT("Template is the requested class"), CurrentTemplate && CurrentTemplate->IsA<ACameraActor>());
	}

	return true;
}

#endif
