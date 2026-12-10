// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TemplateSequenceEditorSubsystem.h"

#include "AssetScriptingUtils.h"
#include "Camera/CameraActor.h"
#include "CameraAnimationSequence.h"
#include "Editor.h"
#include "Factories/TemplateSequenceFactoryUtil.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "ISequencerModule.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneSpawnRegister.h"
#include "ScopedTransaction.h"
#include "TemplateSequence.h"
#include "Tracks/MovieSceneSpawnTrack.h"
#include "UObject/Package.h"
#include "UObject/Stack.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TemplateSequenceEditorSubsystem)

#define LOCTEXT_NAMESPACE "TemplateSequenceEditorSubsystem"

namespace UE::TemplateSequenceEditor::Private
{
	// Callers must return immediately afterwards: this reports the error but does not unwind.
	void RaiseScriptingError(const FString& Message)
	{
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
		}
		else
		{
			FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Error);
		}
	}

	// The movie scene of TemplateSequence when a user could see the asset, and edit it if bRequireWritable, in the
	// content browser. Sequences in the transient package, such as ones built by scripts, have no such policy.
	UMovieScene* GetScriptableMovieScene(UTemplateSequence* TemplateSequence, bool bRequireWritable)
	{
		UMovieScene* MovieScene = IsValid(TemplateSequence) ? TemplateSequence->GetMovieScene() : nullptr;
		if (!TemplateSequence || !MovieScene || !IsValid(TemplateSequence) || !IsValid(MovieScene))
		{
			RaiseScriptingError(TEXT("A valid template sequence is required"));
			return nullptr;
		}
		if (TemplateSequence->GetOutermost() != GetTransientPackage()
			&& AssetScriptingUtils::GetAssetAccess(*TemplateSequence, bRequireWritable) != AssetScriptingUtils::EAssetAccess::Allowed)
		{
			RaiseScriptingError(TEXT("The template sequence is hidden or read-only in this editor"));
			return nullptr;
		}
		if (bRequireWritable && MovieScene->IsReadOnly())
		{
			RaiseScriptingError(TEXT("The template sequence is read-only"));
			return nullptr;
		}
		return MovieScene;
	}
}

TSubclassOf<AActor> UTemplateSequenceEditorSubsystem::GetBoundActorClass(UTemplateSequence* TemplateSequence)
{
	using namespace UE::TemplateSequenceEditor::Private;

	if (!GetScriptableMovieScene(TemplateSequence, false))
	{
		return nullptr;
	}
	if (!TemplateSequence->GetRootObjectBindingID().IsValid()) //-V522
	{
		return nullptr;
	}
	return TemplateSequence->BoundActorClass.LoadSynchronous();
}

FMovieSceneBindingProxy UTemplateSequenceEditorSubsystem::SetBoundActorClass(UTemplateSequence* TemplateSequence, TSubclassOf<AActor> ActorClass)
{
	using namespace UE::TemplateSequenceEditor::Private;

	UMovieScene* MovieScene = GetScriptableMovieScene(TemplateSequence, true);
	if (!MovieScene)
	{
		return FMovieSceneBindingProxy();
	}
	if (!ActorClass)
	{
		RaiseScriptingError(TEXT("An actor class is required"));
		return FMovieSceneBindingProxy();
	}
	if (ActorClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{
		RaiseScriptingError(FString::Printf(TEXT("Actor class '%s' is abstract or deprecated"), *ActorClass->GetPathName()));
		return FMovieSceneBindingProxy();
	}
	if (TemplateSequence->IsA<UCameraAnimationSequence>() && !ActorClass->IsChildOf<ACameraActor>()) //-V522
	{
		RaiseScriptingError(FString::Printf(TEXT("Camera animation sequences can only bind to camera actor classes, not '%s'"), *ActorClass->GetPathName()));
		return FMovieSceneBindingProxy();
	}

	// The root is spawnable 0 and spawnables are sorted by GUID, so with several the replacement may not become the root.
	if (MovieScene->GetSpawnableCount() > 1)
	{
		RaiseScriptingError(FString::Printf(TEXT("The template sequence has %d spawnables; only a single root spawnable can be rebound"), MovieScene->GetSpawnableCount()));
		return FMovieSceneBindingProxy();
	}

	const FGuid PreviousRootBindingID = TemplateSequence->GetRootObjectBindingID();
	if (PreviousRootBindingID.IsValid() && TemplateSequence->BoundActorClass == ActorClass.Get())
	{
		return FMovieSceneBindingProxy(PreviousRootBindingID, TemplateSequence);
	}

	const FScopedTransaction Transaction(LOCTEXT("SetBoundActorClass", "Change Template Sequence Actor Binding"));

	// A spawner refusal modifies nothing, so the transaction ends empty. It must not be canceled: canceling a
	// transaction nested in a caller's transaction discards the caller's whole transaction.
	TValueOrError<FGuid, FText> NewRootBindingID = FTemplateSequenceFactoryUtil::InitializeSpawnable(TemplateSequence, ActorClass);
	if (NewRootBindingID.HasError())
	{
		RaiseScriptingError(FString::Printf(TEXT("Failed to create a spawnable of class '%s': %s"), *ActorClass->GetPathName(), *NewRootBindingID.GetError().ToString()));
		return FMovieSceneBindingProxy();
	}

	FProperty* BoundActorClassProperty = FindFProperty<FProperty>(UTemplateSequence::StaticClass(), GET_MEMBER_NAME_CHECKED(UTemplateSequence, BoundActorClass));
	TemplateSequence->PreEditChange(BoundActorClassProperty);

	TemplateSequence->BoundActorClass = ActorClass.Get();

	if (PreviousRootBindingID.IsValid())
	{
		// Sequencer keeps a preview it spawned for a binding that is removed, so destroy it as the editor's own rebind does.
		Sequencers.RemoveAll([](const TWeakPtr<ISequencer>& WeakSequencer) { return !WeakSequencer.IsValid(); });
		for (const TWeakPtr<ISequencer>& WeakSequencer : Sequencers)
		{
			const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
			if (Sequencer && Sequencer->GetFocusedMovieSceneSequence() == TemplateSequence)
			{
				Sequencer->GetSpawnRegister().DestroySpawnedObject(PreviousRootBindingID, Sequencer->GetFocusedTemplateID(), *Sequencer);
			}
		}

		MovieScene->MoveBindingContents(PreviousRootBindingID, NewRootBindingID.GetValue());
		MovieScene->RemoveSpawnable(PreviousRootBindingID);

		// The moved spawn track replaced the new one but still names the previous root. Evaluation uses the
		// owning binding, but the stored id should not point at a binding that no longer exists.
		if (UMovieSceneSpawnTrack* SpawnTrack = MovieScene->FindTrack<UMovieSceneSpawnTrack>(NewRootBindingID.GetValue()))
		{
			SpawnTrack->SetObjectId(NewRootBindingID.GetValue());
		}
	}

	FPropertyChangedEvent PropertyEvent(BoundActorClassProperty, EPropertyChangeType::ValueSet);
	TemplateSequence->PostEditChangeProperty(PropertyEvent);

	for (const TWeakPtr<ISequencer>& WeakSequencer : Sequencers)
	{
		const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
		if (Sequencer && Sequencer->GetFocusedMovieSceneSequence() == TemplateSequence)
		{
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
		}
	}

	return FMovieSceneBindingProxy(NewRootBindingID.GetValue(), TemplateSequence);
}

void UTemplateSequenceEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");
	OnSequencerCreatedHandle = SequencerModule.RegisterOnSequencerCreated(FOnSequencerCreated::FDelegate::CreateUObject(this, &UTemplateSequenceEditorSubsystem::OnSequencerCreated));
}

void UTemplateSequenceEditorSubsystem::Deinitialize()
{
	if (ISequencerModule* SequencerModule = FModuleManager::GetModulePtr<ISequencerModule>("Sequencer"))
	{
		SequencerModule->UnregisterOnSequencerCreated(OnSequencerCreatedHandle);
	}
	OnSequencerCreatedHandle.Reset();
	Sequencers.Reset();

	Super::Deinitialize();
}

void UTemplateSequenceEditorSubsystem::OnSequencerCreated(TSharedRef<ISequencer> InSequencer)
{
	Sequencers.Add(InSequencer);
}

UObject* UTemplateSequenceEditorSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UTemplateSequenceEditorSubsystem>() : nullptr;
}

TArray<FName> UTemplateSequenceEditorSubsystem::GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	if (Provider && Provider->IsRestricted())
	{
		// The actor class is chosen without consulting the host's class filter.
		return { GET_FUNCTION_NAME_CHECKED(UTemplateSequenceEditorSubsystem, SetBoundActorClass) };
	}
	return {};
}

#undef LOCTEXT_NAMESPACE
