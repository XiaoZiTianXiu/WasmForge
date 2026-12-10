// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Components/StaticMeshComponent.h"
#include "CameraAnimationSequence.h"
#include "CineCameraActor.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/PointLight.h"
#include "Engine/StaticMeshActor.h"
#include "Factories/TemplateSequenceFactoryUtil.h"
#include "ISequencer.h"
#include "ISequencerModule.h"
#include "Modules/ModuleManager.h"
#include "MovieSceneSpawnRegister.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "GameFramework/Info.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieScenePossessable.h"
#include "MovieSceneSpawnable.h"
#include "Engine/World.h"
#include "MovieSceneSequenceID.h"
#include "MovieSceneSequencePlaybackSettings.h"
#include "MovieSceneSequencePlayer.h"
#include "TemplateSequence.h"
#include "TemplateSequenceActor.h"
#include "TemplateSequenceEditorSubsystem.h"
#include "TemplateSequencePlayer.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneSpawnTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTemplateSequenceEditorBoundActorClassTests,
	"AI.Sequencer.TemplateSequenceEditorTools.BoundActorClass",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTemplateSequenceEditorBoundActorClassTests::RunTest(const FString& Parameters)
{
	if (GEditor == nullptr || GEditor->Trans == nullptr)
	{
		AddError(TEXT("The editor and its transaction buffer are required"));
		return false;
	}

	UTemplateSequenceEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UTemplateSequenceEditorSubsystem>();
	if (!TestNotNull(TEXT("Template sequence editor subsystem"), Subsystem))
	{
		return false;
	}

	UPackage* Package = CreatePackage(TEXT("/Temp/TemplateSequenceEditorBoundActorClassTests/TestSequence"));
	TStrongObjectPtr<UTemplateSequence> TemplateSequence(FTemplateSequenceFactoryUtil::CreateTemplateSequence(
		Package, MakeUniqueObjectName(Package, UTemplateSequence::StaticClass(), TEXT("TestSequence")), RF_Public | RF_Standalone,
		UTemplateSequence::StaticClass(), AStaticMeshActor::StaticClass()));
	TStrongObjectPtr<UCameraAnimationSequence> CameraSequence(Cast<UCameraAnimationSequence>(FTemplateSequenceFactoryUtil::CreateTemplateSequence(
		Package, MakeUniqueObjectName(Package, UCameraAnimationSequence::StaticClass(), TEXT("TestCameraSequence")), RF_Public | RF_Standalone,
		UCameraAnimationSequence::StaticClass(), ACameraActor::StaticClass())));
	ON_SCOPE_EXIT
	{
		if (TemplateSequence)
		{
			TemplateSequence->ClearFlags(RF_Public | RF_Standalone);
		}
		if (CameraSequence)
		{
			CameraSequence->ClearFlags(RF_Public | RF_Standalone);
		}
		Package->SetDirtyFlag(false);
	};
	if (!TestNotNull(TEXT("Template sequence"), TemplateSequence.Get()) || !TestNotNull(TEXT("Camera animation sequence"), CameraSequence.Get()))
	{
		return false;
	}

	UMovieScene* MovieScene = TemplateSequence->GetMovieScene();
	const FGuid OriginalRootID = TemplateSequence->GetRootObjectBindingID();
	if (!TestTrue(TEXT("The factory created a root binding"), OriginalRootID.IsValid()))
	{
		return false;
	}
	UMovieScene3DTransformTrack* TransformTrack = MovieScene->AddTrack<UMovieScene3DTransformTrack>(OriginalRootID);
	const FGuid ComponentID = MovieScene->AddPossessable(TEXT("StaticMeshComponent0"), UStaticMeshComponent::StaticClass());
	MovieScene->FindPossessable(ComponentID)->SetParent(OriginalRootID, MovieScene);
	MovieScene->FindSpawnable(OriginalRootID)->AddChildPossessable(ComponentID);

	TestEqual(TEXT("Get returns the factory's class"), Subsystem->GetBoundActorClass(TemplateSequence.Get()), TSubclassOf<AActor>(AStaticMeshActor::StaticClass()));

	// Rebinding replaces the root spawnable and carries its tracks over.
	const FMovieSceneBindingProxy NewRoot = Subsystem->SetBoundActorClass(TemplateSequence.Get(), APointLight::StaticClass());
	if (!TestTrue(TEXT("Set returns a binding"), NewRoot.BindingID.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("Set returns a binding in the sequence"), NewRoot.Sequence.Get(), static_cast<UMovieSceneSequence*>(TemplateSequence.Get()));
	TestNotEqual(TEXT("The root binding is replaced"), NewRoot.BindingID, OriginalRootID);
	TestEqual(TEXT("The returned binding is the new root"), TemplateSequence->GetRootObjectBindingID(), NewRoot.BindingID);
	TestEqual(TEXT("Only one spawnable remains"), MovieScene->GetSpawnableCount(), 1);
	TestNull(TEXT("The previous root is removed"), MovieScene->FindSpawnable(OriginalRootID));
	const UObject* RootTemplate = TemplateSequence->GetRootObjectSpawnableTemplate();
	TestTrue(TEXT("The root template is the new class"), RootTemplate && RootTemplate->IsA<APointLight>());
	TestEqual(TEXT("Get returns the new class"), Subsystem->GetBoundActorClass(TemplateSequence.Get()), TSubclassOf<AActor>(APointLight::StaticClass()));
	TestEqual(TEXT("The transform track moved to the new root"), MovieScene->FindTrack<UMovieScene3DTransformTrack>(NewRoot.BindingID), TransformTrack);
	const FMovieSceneBinding* NewRootBinding = MovieScene->FindBinding(NewRoot.BindingID);
	const FMovieSceneSpawnable* NewRootSpawnable = MovieScene->FindSpawnable(NewRoot.BindingID);
	const FMovieScenePossessable* ComponentPossessable = MovieScene->FindPossessable(ComponentID);
	if (!TestNotNull(TEXT("The new root has a binding"), NewRootBinding)
		|| !TestNotNull(TEXT("The new root is a spawnable"), NewRootSpawnable)
		|| !TestNotNull(TEXT("The component binding still exists"), ComponentPossessable))
	{
		return false;
	}
	const UMovieSceneSpawnTrack* SpawnTrack = MovieScene->FindTrack<UMovieSceneSpawnTrack>(NewRoot.BindingID);
	TestEqual(TEXT("The new root has one spawn track"), NewRootBinding->GetTracks().FilterByPredicate([](const UMovieSceneTrack* Track) { return Track->IsA<UMovieSceneSpawnTrack>(); }).Num(), 1);
	TestTrue(TEXT("The spawn track names the new root"), SpawnTrack && SpawnTrack->GetObjectId() == NewRoot.BindingID);
	TestEqual(TEXT("The component binding moved to the new root"), ComponentPossessable->GetParent(), NewRoot.BindingID);
	TestTrue(TEXT("The new root lists the component binding"), NewRootSpawnable->GetChildPossessables().Contains(ComponentID));

	// Rebinding to the current class is a no-op.
	const FMovieSceneBindingProxy SameRoot = Subsystem->SetBoundActorClass(TemplateSequence.Get(), APointLight::StaticClass());
	TestEqual(TEXT("Setting the current class keeps the root binding"), SameRoot.BindingID, NewRoot.BindingID);

	// The rebind is a single undoable transaction.
	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo restores the class"), Subsystem->GetBoundActorClass(TemplateSequence.Get()), TSubclassOf<AActor>(AStaticMeshActor::StaticClass()));
	TestEqual(TEXT("Undo restores the root binding"), TemplateSequence->GetRootObjectBindingID(), OriginalRootID);
	TestEqual(TEXT("Undo moves the transform track back"), MovieScene->FindTrack<UMovieScene3DTransformTrack>(OriginalRootID), TransformTrack);
	const UMovieSceneSpawnTrack* RestoredSpawnTrack = MovieScene->FindTrack<UMovieSceneSpawnTrack>(OriginalRootID);
	TestTrue(TEXT("Undo restores the spawn track's root id"), RestoredSpawnTrack && RestoredSpawnTrack->GetObjectId() == OriginalRootID);
	TestEqual(TEXT("Undo moves the component binding back"), MovieScene->FindPossessable(ComponentID)->GetParent(), OriginalRootID);
	GEditor->RedoTransaction();
	TestEqual(TEXT("Redo reapplies the class"), Subsystem->GetBoundActorClass(TemplateSequence.Get()), TSubclassOf<AActor>(APointLight::StaticClass()));
	TestEqual(TEXT("Redo moves the component binding again"), MovieScene->FindPossessable(ComponentID)->GetParent(), NewRoot.BindingID);

	// Playing the rebound sequence spawns the new class from the new root binding.
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false);
		World->AddToRoot();
		ON_SCOPE_EXIT
		{
			World->RemoveFromRoot();
			World->DestroyWorld(false);
		};

		ATemplateSequenceActor* PlaybackActor = nullptr;
		UTemplateSequencePlayer* Player = UTemplateSequencePlayer::CreateTemplateSequencePlayer(World, TemplateSequence.Get(), FMovieSceneSequencePlaybackSettings(), PlaybackActor);
		if (!TestNotNull(TEXT("Template sequence player"), Player) || !TestNotNull(TEXT("Template sequence actor"), PlaybackActor))
		{
			return false;
		}
		// With no override object the actor would otherwise suppress the root spawnable.
		PlaybackActor->BindingOverride.bOverridesDefault = false;
		Player->PlayTo(FMovieSceneSequencePlaybackParams(MovieScene->GetPlaybackRange().GetLowerBoundValue(), EUpdatePositionMethod::Play), FMovieSceneSequencePlayToParams());

		const TArrayView<TWeakObjectPtr<>> SpawnedObjects = Player->FindBoundObjects(NewRoot.BindingID, MovieSceneSequenceID::Root);
		TestEqual(TEXT("Playback spawns one object for the new root"), SpawnedObjects.Num(), 1);
		TestTrue(TEXT("Playback spawns the new class"), SpawnedObjects.Num() == 1 && SpawnedObjects[0].IsValid() && SpawnedObjects[0]->IsA<APointLight>());
		TestEqual(TEXT("Playback spawns nothing for the removed root"), Player->FindBoundObjects(OriginalRootID, MovieSceneSequenceID::Root).Num(), 0);

		Player->Stop();
		World->DestroyActor(PlaybackActor);
	}

	// Camera animation sequences accept camera actor subclasses.
	const FGuid OriginalCameraRootID = CameraSequence->GetRootObjectBindingID();
	const FMovieSceneBindingProxy CineCameraRoot = Subsystem->SetBoundActorClass(CameraSequence.Get(), ACineCameraActor::StaticClass());
	TestTrue(TEXT("Camera sequence rebinds to a camera subclass"), CineCameraRoot.BindingID.IsValid() && CineCameraRoot.BindingID != OriginalCameraRootID);
	TestEqual(TEXT("Camera sequence reports the camera subclass"), Subsystem->GetBoundActorClass(CameraSequence.Get()), TSubclassOf<AActor>(ACineCameraActor::StaticClass()));

	// A stored class without a root binding to spawn it is not reported.
	{
		TStrongObjectPtr<UTemplateSequence> UnboundSequence(NewObject<UTemplateSequence>(GetTransientPackage(), NAME_None, RF_Transient));
		UnboundSequence->Initialize();
		UnboundSequence->BoundActorClass = APointLight::StaticClass();
		TestNull(TEXT("A sequence without a root binding reports None"), Subsystem->GetBoundActorClass(UnboundSequence.Get()).Get());

		const FMovieSceneBindingProxy FirstRoot = Subsystem->SetBoundActorClass(UnboundSequence.Get(), APointLight::StaticClass());
		TestTrue(TEXT("Setting a class on a sequence without a root creates one"), FirstRoot.BindingID.IsValid() && UnboundSequence->GetRootObjectBindingID() == FirstRoot.BindingID);
		TestEqual(TEXT("The created root reports its class"), Subsystem->GetBoundActorClass(UnboundSequence.Get()), TSubclassOf<AActor>(APointLight::StaticClass()));
	}

	// Each rejection below logs its script message followed by an empty script call stack.
	AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, 7);

	AddExpectedErrorPlain(TEXT("A valid template sequence is required"), EAutomationExpectedErrorFlags::Contains, 2);
	TestNull(TEXT("Get on a null sequence returns None"), Subsystem->GetBoundActorClass(nullptr).Get());
	TestFalse(TEXT("Set on a null sequence fails"), Subsystem->SetBoundActorClass(nullptr, APointLight::StaticClass()).BindingID.IsValid());

	AddExpectedErrorPlain(TEXT("An actor class is required"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("A null class fails"), Subsystem->SetBoundActorClass(TemplateSequence.Get(), nullptr).BindingID.IsValid());

	AddExpectedErrorPlain(TEXT("is abstract or deprecated"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("An abstract class fails"), Subsystem->SetBoundActorClass(TemplateSequence.Get(), AInfo::StaticClass()).BindingID.IsValid());

	AddExpectedErrorPlain(TEXT("can only bind to camera actor classes"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("A camera sequence rejects a non-camera class"), Subsystem->SetBoundActorClass(CameraSequence.Get(), APointLight::StaticClass()).BindingID.IsValid());
	TestEqual(TEXT("The rejected class leaves the camera sequence unchanged"), Subsystem->GetBoundActorClass(CameraSequence.Get()), TSubclassOf<AActor>(ACineCameraActor::StaticClass()));

	AddExpectedErrorPlain(TEXT("only a single root spawnable can be rebound"), EAutomationExpectedErrorFlags::Contains, 1);
	{
		TStrongObjectPtr<UTemplateSequence> MultiSpawnableSequence(NewObject<UTemplateSequence>(GetTransientPackage(), NAME_None, RF_Transient));
		MultiSpawnableSequence->Initialize();
		FTemplateSequenceFactoryUtil::InitializeSpawnable(MultiSpawnableSequence.Get(), AStaticMeshActor::StaticClass());
		FTemplateSequenceFactoryUtil::InitializeSpawnable(MultiSpawnableSequence.Get(), APointLight::StaticClass());
		if (TestEqual(TEXT("The sequence has two spawnables"), MultiSpawnableSequence->GetMovieScene()->GetSpawnableCount(), 2))
		{
			TestFalse(TEXT("A sequence with several spawnables fails"), Subsystem->SetBoundActorClass(MultiSpawnableSequence.Get(), ACameraActor::StaticClass()).BindingID.IsValid());
			TestEqual(TEXT("The rejected rebind leaves both spawnables"), MultiSpawnableSequence->GetMovieScene()->GetSpawnableCount(), 2);
		}
	}

	AddExpectedErrorPlain(TEXT("The template sequence is read-only"), EAutomationExpectedErrorFlags::Contains, 1);
	MovieScene->SetReadOnly(true);
	TestFalse(TEXT("A read-only sequence fails"), Subsystem->SetBoundActorClass(TemplateSequence.Get(), AStaticMeshActor::StaticClass()).BindingID.IsValid());
	MovieScene->SetReadOnly(false);
	TestEqual(TEXT("The rejected rebind leaves the class unchanged"), Subsystem->GetBoundActorClass(TemplateSequence.Get()), TSubclassOf<AActor>(APointLight::StaticClass()));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTemplateSequenceEditorBoundActorClassOpenInSequencerTests,
	"AI.Sequencer.TemplateSequenceEditorTools.BoundActorClassOpenInSequencer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTemplateSequenceEditorBoundActorClassOpenInSequencerTests::RunTest(const FString& Parameters)
{
	UTemplateSequenceEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UTemplateSequenceEditorSubsystem>() : nullptr;
	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Template sequence editor subsystem"), Subsystem) || !TestNotNull(TEXT("Asset editor subsystem"), AssetEditorSubsystem))
	{
		return false;
	}

	UPackage* Package = CreatePackage(TEXT("/Temp/TemplateSequenceEditorBoundActorClassTests/OpenSequence"));
	TStrongObjectPtr<UTemplateSequence> TemplateSequence(FTemplateSequenceFactoryUtil::CreateTemplateSequence(
		Package, MakeUniqueObjectName(Package, UTemplateSequence::StaticClass(), TEXT("OpenSequence")), RF_Public | RF_Standalone,
		UTemplateSequence::StaticClass(), AStaticMeshActor::StaticClass()));
	if (!TestNotNull(TEXT("Template sequence"), TemplateSequence.Get()))
	{
		return false;
	}

	// The template sequence toolkit does not expose its Sequencer, so capture it as it is created.
	TWeakPtr<ISequencer> WeakSequencer;
	ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");
	const FDelegateHandle SequencerCreatedHandle = SequencerModule.RegisterOnSequencerCreated(
		FOnSequencerCreated::FDelegate::CreateLambda([&WeakSequencer](TSharedRef<ISequencer> InSequencer) { WeakSequencer = InSequencer; }));
	ON_SCOPE_EXIT
	{
		SequencerModule.UnregisterOnSequencerCreated(SequencerCreatedHandle);
		AssetEditorSubsystem->CloseAllEditorsForAsset(TemplateSequence.Get());
		TemplateSequence->ClearFlags(RF_Public | RF_Standalone);
		Package->SetDirtyFlag(false);
	};

	AssetEditorSubsystem->OpenEditorForAsset(TemplateSequence.Get());
	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!TestTrue(TEXT("Sequencer opened for the template sequence"), Sequencer.IsValid() && Sequencer->GetRootMovieSceneSequence() == TemplateSequence.Get()))
	{
		return false;
	}

	const FGuid OriginalRootID = TemplateSequence->GetRootObjectBindingID();
	Sequencer->ForceEvaluate();
	const TWeakObjectPtr<> OldPreviewActor = Sequencer->GetSpawnRegister().FindSpawnedObject(OriginalRootID, Sequencer->GetFocusedTemplateID());
	if (!TestTrue(TEXT("Sequencer spawned a preview of the original class"), OldPreviewActor.IsValid() && OldPreviewActor->IsA<AStaticMeshActor>()))
	{
		return false;
	}

	const FMovieSceneBindingProxy NewRoot = Subsystem->SetBoundActorClass(TemplateSequence.Get(), APointLight::StaticClass());
	Sequencer->ForceEvaluate();

	TestFalse(TEXT("The preview of the replaced root is destroyed"), IsValid(OldPreviewActor.Get()));
	const TWeakObjectPtr<> NewPreviewActor = Sequencer->GetSpawnRegister().FindSpawnedObject(NewRoot.BindingID, Sequencer->GetFocusedTemplateID());
	TestTrue(TEXT("Sequencer spawns a preview of the new class"), NewPreviewActor.IsValid() && NewPreviewActor->IsA<APointLight>());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
