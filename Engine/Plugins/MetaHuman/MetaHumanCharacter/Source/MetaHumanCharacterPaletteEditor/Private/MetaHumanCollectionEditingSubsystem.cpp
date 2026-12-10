// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCollectionEditingSubsystem.h"

#include "MetaHumanCharacterPaletteEditorLog.h"
#include "MetaHumanCollection.h"
#include "MetaHumanCollectionEditingSession.h"
#include "MetaHumanCollectionSessionHandle.h"
#include "MetaHumanEditingSessionBase.h"
#include "MetaHumanEditingSessionUtils.h"
#include "MetaHumanInstance.h"
#include "MetaHumanInstanceEditingSession.h"
#include "MetaHumanInstanceSessionHandle.h"
#include "MetaHumanSessionHandleBase.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Logging/StructuredLog.h"
#include "Misc/CoreDelegates.h"
#include "Misc/TransactionObjectEvent.h"
#include "UObject/Package.h"
#include "UObject/PackageReload.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "MetaHumanCollectionEditingSession"

using UE::MetaHuman::Private::FReferencedObjectCache;
using UE::MetaHuman::Private::SucceedOrRaiseScriptError;
using UE::MetaHuman::Private::UnpackValidatedCollection;
using UE::MetaHuman::Private::ValidateCollectionForUnpack;

namespace
{
bool DoesCollectionTransactionChangeAuthoring(const FTransactionObjectEvent& Event)
{
	if (Event.HasNonPropertyChanges())
	{
		return true;
	}
	for (FName PropertyName : Event.GetChangedProperties())
	{
		const FProperty* Property = FindFProperty<FProperty>(UMetaHumanCollection::StaticClass(), PropertyName);
		if (!UMetaHumanCollectionEditingSession::IsDirectCollectionSetting(Property)
			&& PropertyName != GET_MEMBER_NAME_CHECKED(UMetaHumanCollection, bAutoBuildForPreview)
			&& PropertyName != GET_MEMBER_NAME_CHECKED(UMetaHumanCollection, bBuildAllItemsForPreview))
		{
			return true;
		}
	}
	return false;
}

bool IsValidScriptClientLabel(const FString& ClientLabel)
{
	return !ClientLabel.IsEmpty() && !ClientLabel.StartsWith(TEXT("<"));
}
}

void UMetaHumanCollectionEditingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddUObject(this, &UMetaHumanCollectionEditingSubsystem::OnObjectPropertyChanged);
	ObjectTransactedHandle = FCoreUObjectDelegates::OnObjectTransacted.AddUObject(this, &UMetaHumanCollectionEditingSubsystem::OnObjectTransacted);
	RegisterTransactionCallbacks();
	PostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddUObject(this, &UMetaHumanCollectionEditingSubsystem::RegisterTransactionCallbacks);
	// Sessions outlive asset editors, so the subsystem must let go of assets that are going away.
	AssetsPreDeleteHandle = FEditorDelegates::OnAssetsPreDelete.AddUObject(this, &UMetaHumanCollectionEditingSubsystem::OnAssetsPreDelete);
	PackageReloadedHandle = FCoreUObjectDelegates::OnPackageReloaded.AddUObject(this, &UMetaHumanCollectionEditingSubsystem::OnPackageReloaded);
	PreGarbageCollectHandle = FCoreUObjectDelegates::GetPreGarbageCollectDelegate().AddUObject(this, &UMetaHumanCollectionEditingSubsystem::OnPreGarbageCollect);
}

void UMetaHumanCollectionEditingSubsystem::OnAssetsPreDelete(const TArray<UObject*>& Objects)
{
	for (UObject* Object : Objects)
	{
		if (UMetaHumanCollection* Collection = Cast<UMetaHumanCollection>(Object))
		{
			ReleaseCollectionSession(Collection, true);
		}
		else if (UMetaHumanInstance* Instance = Cast<UMetaHumanInstance>(Object))
		{
			ReleaseInstanceSession(Instance, true);
		}
	}
}

void UMetaHumanCollectionEditingSubsystem::OnPackageReloaded(EPackageReloadPhase Phase, FPackageReloadedEvent* Event)
{
	if (Phase != EPackageReloadPhase::PrePackageFixup || !Event)
	{
		return;
	}

	const UPackage* OldPackage = Event->GetOldPackage();
	TArray<UMetaHumanCollection*> CollectionsToRelease;
	for (const TPair<TObjectPtr<UMetaHumanCollection>, TObjectPtr<UMetaHumanCollectionEditingSession>>& Entry : Sessions)
	{
		if (Entry.Key && Entry.Key->GetOutermost() == OldPackage)
		{
			CollectionsToRelease.Add(Entry.Key);
		}
	}
	for (UMetaHumanCollection* Collection : CollectionsToRelease)
	{
		ReleaseCollectionSession(Collection, true);
	}

	TArray<UMetaHumanInstance*> InstancesToRelease;
	for (const TPair<TObjectPtr<UMetaHumanInstance>, TObjectPtr<UMetaHumanInstanceEditingSession>>& Entry : InstanceSessions)
	{
		if (Entry.Key && Entry.Key->GetOutermost() == OldPackage)
		{
			InstancesToRelease.Add(Entry.Key);
		}
	}
	for (UMetaHumanInstance* Instance : InstancesToRelease)
	{
		ReleaseInstanceSession(Instance, true);
	}
}

void UMetaHumanCollectionEditingSubsystem::Deinitialize()
{
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(PropertyChangedHandle);
	FCoreUObjectDelegates::OnObjectTransacted.Remove(ObjectTransactedHandle);
	if (TransactionBuffer.IsValid())
	{
		TransactionBuffer->OnTransactionStateChanged().Remove(TransactionStateChangedHandle);
	}
	TransactionBuffer.Reset();
	FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInitHandle);
	FEditorDelegates::OnAssetsPreDelete.Remove(AssetsPreDeleteHandle);
	FCoreUObjectDelegates::OnPackageReloaded.Remove(PackageReloadedHandle);
	FCoreUObjectDelegates::GetPreGarbageCollectDelegate().Remove(PreGarbageCollectHandle);
	for (const TPair<TObjectPtr<UMetaHumanCollection>, TObjectPtr<UMetaHumanCollectionEditingSession>>& Entry : Sessions)
	{
		if (Entry.Value)
		{
			Entry.Value->Deactivate();
		}
	}
	for (const TPair<TObjectPtr<UMetaHumanInstance>, TObjectPtr<UMetaHumanInstanceEditingSession>>& Entry : InstanceSessions)
	{
		if (Entry.Value)
		{
			Entry.Value->Deactivate();
		}
	}
	Sessions.Empty();
	InstanceSessions.Empty();
	Super::Deinitialize();
}

void UMetaHumanCollectionEditingSubsystem::OnObjectPropertyChanged(UObject* ChangedObject, FPropertyChangedEvent& Event)
{
	// PostEditUndo emits an unnamed property event; use the transaction's property delta instead.
	if (!ChangedObject || GIsTransacting || bUndoRedoInProgress)
	{
		return;
	}

	// A script that kept staged objects from an earlier execution writes to staging that's no longer in use.
	if (UMetaHumanEditingSessionBase* OwningSession = ChangedObject->GetTypedOuter<UMetaHumanEditingSessionBase>())
	{
		if (!OwningSession->IsActive() || !OwningSession->IsCurrentStagedObject(ChangedObject))
		{
			// Package reloads redirect references in every loaded object, which isn't a write by anyone.
			if (Event.ChangeType == EPropertyChangeType::Redirected)
			{
				return;
			}
			const FString Message = FString::Printf(
				TEXT("'%s' was changed, but it's staging of %s that is no longer in use, so the change has no effect. Reopen the session at the start of every script execution and fetch staged objects from the handle again."),
				*ChangedObject->GetPathName(), *GetNameSafe(OwningSession->GetSourceAsset()));
			if (OwningSession->IsActive())
			{
				OwningSession->ReportExternalWrite(Message);
			}
			else if (UMetaHumanEditingSessionBase* CurrentSession = FindActiveSession(OwningSession->GetSourceAsset()))
			{
				CurrentSession->ReportExternalWrite(Message);
			}
			else
			{
				// The script's next step is to reopen the session, so its first handle call reports the write.
				UE_LOGFMT(LogMetaHumanCharacterPaletteEditor, Error, "MetaHuman editing session: {Message}", Message);
				UnreportedReleasedStagingWrites.FindOrAdd(OwningSession->GetSourceAsset()).Add(Message);
			}
			return;
		}
	}

	// Notifications may close/open sessions. Snapshot both registries before invoking callbacks.
	TArray<TStrongObjectPtr<UMetaHumanCollectionEditingSession>> CollectionSessions;
	TArray<TStrongObjectPtr<UMetaHumanInstanceEditingSession>> StandaloneSessions;
	for (const TPair<TObjectPtr<UMetaHumanCollection>, TObjectPtr<UMetaHumanCollectionEditingSession>>& Entry : Sessions)
	{
		CollectionSessions.Emplace(Entry.Value.Get());
	}
	for (const TPair<TObjectPtr<UMetaHumanInstance>, TObjectPtr<UMetaHumanInstanceEditingSession>>& Entry : InstanceSessions)
	{
		StandaloneSessions.Emplace(Entry.Value.Get());
	}

	for (const TStrongObjectPtr<UMetaHumanCollectionEditingSession>& Session : CollectionSessions)
	{
		if (Session.Get() && Session->IsActive())
		{
			if (ChangedObject == Session->GetSourceCollection())
			{
				Session->NotifySourcePropertyChanged(Event.MemberProperty);
			}
			else
			{
				Session->NotifyStagedPropertyChanged(ChangedObject, Event);
			}
		}
	}
	for (const TStrongObjectPtr<UMetaHumanInstanceEditingSession>& Session : StandaloneSessions)
	{
		if (Session.Get() && Session->IsActive() && Session->OwnsStagedObject(ChangedObject))
		{
			Session->NotifyStagedPropertyChanged(ChangedObject, Event);
		}
	}
}

void UMetaHumanCollectionEditingSubsystem::RegisterTransactionCallbacks()
{
	UTransBuffer* Buffer = GEditor ? Cast<UTransBuffer>(GEditor->Trans) : nullptr;
	if (!Buffer || TransactionBuffer.Get() == Buffer)
	{
		return;
	}
	if (TransactionBuffer.IsValid())
	{
		TransactionBuffer->OnTransactionStateChanged().Remove(TransactionStateChangedHandle);
	}
	TransactionBuffer = Buffer;
	TransactionStateChangedHandle = Buffer->OnTransactionStateChanged().AddUObject(this, &UMetaHumanCollectionEditingSubsystem::OnTransactionStateChanged);
}

void UMetaHumanCollectionEditingSubsystem::OnTransactionStateChanged(const FTransactionContext& Context, ETransactionStateEventType State)
{
	if (State == ETransactionStateEventType::UndoRedoStarted)
	{
		bUndoRedoInProgress = true;
		TransactedSourceCollections.Reset();
		TransactedDefaultInstanceCollections.Reset();
		TransactedSourceObjects.Reset();
		for (const auto& Entry : Sessions)
		{
			if (Entry.Value && Entry.Value->IsActive())
			{
				Entry.Value->BeginUndoRedo();
			}
		}
		for (const auto& Entry : InstanceSessions)
		{
			if (Entry.Value && Entry.Value->IsActive())
			{
				Entry.Value->BeginUndoRedo();
			}
		}
	}
	else if (State == ETransactionStateEventType::UndoRedoFinalized && bUndoRedoInProgress)
	{
		ReconcileTransactedSourceObjects();
	}
}

void UMetaHumanCollectionEditingSubsystem::ReconcileTransactedSourceObjects()
{
	// Resolve live membership after every record has been restored, before any staging resync.
	FReferencedObjectCache ReferenceCache;
	TSet<UMetaHumanInstance*> ChangedStandaloneInstances;
	for (const TWeakObjectPtr<UObject>& WeakObject : TransactedSourceObjects)
	{
		UObject* Object = WeakObject.Get();
		if (!Object)
		{
			continue;
		}
		if (UMetaHumanCollection* Collection = Object->GetTypedOuter<UMetaHumanCollection>())
		{
			// Collections owned by another asset, e.g. a Character's internal Collection, are managed
			// by their owner's editor, not by sessions.
			if (Collection->IsAsset() && ReferenceCache.IsObjectReferencedByRoot(Collection, Object))
			{
				UMetaHumanInstance* DefaultInstance = Collection->GetMutableDefaultInstance();
				if (Object == DefaultInstance || Object->IsIn(DefaultInstance))
				{
					TransactedDefaultInstanceCollections.Add(Collection);
				}
				else
				{
					TransactedSourceCollections.Add(Collection);
				}
			}
		}
		else
		{
			UMetaHumanInstance* Instance = Cast<UMetaHumanInstance>(Object);
			if (!Instance)
			{
				Instance = Object->GetTypedOuter<UMetaHumanInstance>();
			}
			if (Instance && Instance->IsAsset() && ReferenceCache.IsObjectReferencedByRoot(Instance, Object))
			{
				ChangedStandaloneInstances.Add(Instance);
			}
		}
	}
	for (const TPair<TObjectPtr<UMetaHumanInstance>, TObjectPtr<UMetaHumanInstanceEditingSession>>& Entry : InstanceSessions)
	{
		if (ChangedStandaloneInstances.Contains(Entry.Key) && Entry.Value && Entry.Value->IsActive())
		{
			Entry.Value->NotifySourceTransacted();
		}
	}
	for (const TWeakObjectPtr<UMetaHumanCollection>& Collection : TransactedSourceCollections)
	{
		if (Collection.IsValid())
		{
			Collection->ReconcileAuthoringUndo();
			Collection->MarkPackageDirty();
		}
	}
	for (const TWeakObjectPtr<UMetaHumanCollection>& Collection : TransactedDefaultInstanceCollections)
	{
		if (Collection.IsValid() && !TransactedSourceCollections.Contains(Collection))
		{
			Collection->ReconcileDefaultInstanceUndo();
			Collection->MarkPackageDirty();
		}
	}
	for (UMetaHumanInstance* Instance : ChangedStandaloneInstances)
	{
		Instance->ClearAssemblyOutput();
		Instance->NotifyAssemblyOutputInvalidated();
	}

	// Notifications may close/open sessions. Snapshot the registry and hold objects through callbacks.
	TArray<TStrongObjectPtr<UMetaHumanCollectionEditingSession>> CollectionSessions;
	TArray<TStrongObjectPtr<UMetaHumanInstanceEditingSession>> StandaloneSessions;
	for (const auto& Entry : Sessions)
	{
		CollectionSessions.Emplace(Entry.Value.Get());
	}
	for (const auto& Entry : InstanceSessions)
	{
		StandaloneSessions.Emplace(Entry.Value.Get());
	}
	bUndoRedoInProgress = false;
	for (const TStrongObjectPtr<UMetaHumanCollectionEditingSession>& Session : CollectionSessions)
	{
		if (Session.IsValid() && Session->IsActive())
		{
			Session->EndUndoRedo(TransactedSourceCollections.Contains(Session->GetSourceCollection()),
				TransactedDefaultInstanceCollections.Contains(Session->GetSourceCollection()));
		}
	}
	for (const TStrongObjectPtr<UMetaHumanInstanceEditingSession>& Session : StandaloneSessions)
	{
		if (Session.IsValid() && Session->IsActive())
		{
			Session->EndUndoRedo();
			if (TransactedSourceCollections.Contains(Session->GetObservedCollection()))
			{
				Session->OnSourceCollectionBuilt();
			}
		}
	}
	TransactedSourceCollections.Reset();
	TransactedDefaultInstanceCollections.Reset();
	TransactedSourceObjects.Reset();
}

void UMetaHumanCollectionEditingSubsystem::OnObjectTransacted(UObject* ChangedObject, const FTransactionObjectEvent& Event)
{
	if (!IsValid(ChangedObject) || Event.GetEventType() != ETransactionObjectEventType::UndoRedo
		|| (!Event.HasPropertyChanges() && !Event.HasNonPropertyChanges()))
	{
		return;
	}
	const bool bSingleNotification = !bUndoRedoInProgress;
	if (bSingleNotification)
	{
		OnTransactionStateChanged(FTransactionContext(), ETransactionStateEventType::UndoRedoStarted);
	}
	if (ChangedObject->GetOutermost() != GetTransientPackage() && !ChangedObject->IsTemplate())
	{
		if (UMetaHumanCollection* Collection = Cast<UMetaHumanCollection>(ChangedObject))
		{
			if (Collection->IsAsset() && DoesCollectionTransactionChangeAuthoring(Event))
			{
				TransactedSourceCollections.Add(Collection);
			}
		}
		else if (ChangedObject->GetTypedOuter<UMetaHumanCollection>()
			|| Cast<UMetaHumanInstance>(ChangedObject) || ChangedObject->GetTypedOuter<UMetaHumanInstance>())
		{
			TransactedSourceObjects.Add(ChangedObject);
		}
	}
	for (const TPair<TObjectPtr<UMetaHumanCollection>, TObjectPtr<UMetaHumanCollectionEditingSession>>& Entry : Sessions)
	{
		if (Entry.Value && Entry.Value->IsActive())
		{
			Entry.Value->NotifyObjectTransacted(ChangedObject, Event);
		}
	}
	for (const TPair<TObjectPtr<UMetaHumanInstance>, TObjectPtr<UMetaHumanInstanceEditingSession>>& Entry : InstanceSessions)
	{
		if (Entry.Value && Entry.Value->IsActive())
		{
			// Source changes are resolved by ReconcileTransactedSourceObjects once every record is restored.
			if (ChangedObject == Entry.Value)
			{
				Entry.Value->NotifyStateTransacted();
			}
			else if (Entry.Value->OwnsStagedObject(ChangedObject))
			{
				Entry.Value->MarkEdited();
			}
		}
	}
	if (bSingleNotification)
	{
		ReconcileTransactedSourceObjects();
	}
}

void UMetaHumanCollectionEditingSubsystem::ReleaseSessionIfUnused(UMetaHumanEditingSessionBase* Session)
{
	if (!Session || !Session->IsActive() || Session->HasAnyUnappliedEdits() || !Session->GetOpenHandles().IsEmpty())
	{
		return;
	}
	if (UMetaHumanCollectionEditingSession* CollectionSession = Cast<UMetaHumanCollectionEditingSession>(Session))
	{
		if (FindCollectionSession(CollectionSession->GetSourceCollection()) == CollectionSession)
		{
			ReleaseCollectionSession(CollectionSession->GetSourceCollection(), false);
		}
	}
	else if (UMetaHumanInstanceEditingSession* InstanceSession = Cast<UMetaHumanInstanceEditingSession>(Session))
	{
		if (FindInstanceSession(InstanceSession->GetSourceInstance()) == InstanceSession)
		{
			ReleaseInstanceSession(InstanceSession->GetSourceInstance(), false);
		}
	}
}

void UMetaHumanCollectionEditingSubsystem::OnPreGarbageCollect()
{
	// Gives scripts until the next garbage collection to reuse a session before it's torn down and rebuilt.
	const FText Reason = LOCTEXT("IdleHandleReason", "it had no unapplied changes when garbage collection ran");
	TArray<UMetaHumanEditingSessionBase*> SessionsToCheck;
	for (const TPair<TObjectPtr<UMetaHumanCollection>, TObjectPtr<UMetaHumanCollectionEditingSession>>& Entry : Sessions)
	{
		SessionsToCheck.Add(Entry.Value);
	}
	for (const TPair<TObjectPtr<UMetaHumanInstance>, TObjectPtr<UMetaHumanInstanceEditingSession>>& Entry : InstanceSessions)
	{
		SessionsToCheck.Add(Entry.Value);
	}
	for (UMetaHumanEditingSessionBase* Session : SessionsToCheck)
	{
		if (Session && Session->IsActive())
		{
			Session->CloseIdleScriptHandles(Reason);
		}
	}
}

TValueOrError<void, FText> UMetaHumanCollectionEditingSubsystem::TryUnpackCollection(UMetaHumanCollection* Collection)
{
	if (UMetaHumanCollectionEditingSession* Session = FindCollectionSession(Collection))
	{
		return Session->TryUnpackCommittedAssets();
	}
	TValueOrError<void, FText> Validation = ValidateCollectionForUnpack(Collection);
	if (Validation.HasError())
	{
		return Validation;
	}
	return UnpackValidatedCollection(Collection, TFunction<void()>());
}

bool UMetaHumanCollectionEditingSubsystem::UnpackCollection(UMetaHumanCollection* Collection)
{
	return SucceedOrRaiseScriptError(TryUnpackCollection(Collection));
}

void UMetaHumanCollectionEditingSubsystem::ReleaseCollectionSession(UMetaHumanCollection* Collection, bool bDiscardUnappliedEdits)
{
	if (TObjectPtr<UMetaHumanCollectionEditingSession>* Existing = Sessions.Find(Collection))
	{
		// Toolkit closure must not let a new workspace bypass an in-flight unpack.
		if ((*Existing) && (*Existing)->IsBusy())
		{
			return;
		}
		if (!(*Existing) || bDiscardUnappliedEdits || !(*Existing)->HasUnappliedEdits())
		{
			if (*Existing)
			{
				(*Existing)->Deactivate();
			}
			Sessions.Remove(Collection);
		}
	}
}

void UMetaHumanCollectionEditingSubsystem::ReleaseInstanceSession(UMetaHumanInstance* Instance, bool bDiscardUnappliedEdits)
{
	if (TObjectPtr<UMetaHumanInstanceEditingSession>* Existing = InstanceSessions.Find(Instance))
	{
		if (!(*Existing) || bDiscardUnappliedEdits || !(*Existing)->HasUnappliedEdits())
		{
			if (*Existing)
			{
				(*Existing)->Deactivate();
			}
			InstanceSessions.Remove(Instance);
		}
	}
}

UMetaHumanInstanceEditingSession* UMetaHumanCollectionEditingSubsystem::FindInstanceSession(UMetaHumanInstance* Instance) const
{
	const TObjectPtr<UMetaHumanInstanceEditingSession>* Existing = InstanceSessions.Find(Instance);
	return Existing && (*Existing) && (*Existing)->IsActive() ? Existing->Get() : nullptr;
}

UMetaHumanCollectionEditingSession* UMetaHumanCollectionEditingSubsystem::FindCollectionSession(UMetaHumanCollection* Collection) const
{
	const TObjectPtr<UMetaHumanCollectionEditingSession>* Existing = Sessions.Find(Collection);
	return Existing && (*Existing) && (*Existing)->IsActive() ? Existing->Get() : nullptr;
}

TArray<UMetaHumanCollectionEditingSession*> UMetaHumanCollectionEditingSubsystem::GetActiveCollectionSessions() const
{
	TArray<UMetaHumanCollectionEditingSession*> Result;
	for (const TPair<TObjectPtr<UMetaHumanCollection>, TObjectPtr<UMetaHumanCollectionEditingSession>>& Pair : Sessions)
	{
		if (Pair.Value && Pair.Value->IsActive())
		{
			Result.Add(Pair.Value);
		}
	}
	return Result;
}

TArray<UMetaHumanInstanceEditingSession*> UMetaHumanCollectionEditingSubsystem::GetActiveInstanceSessions() const
{
	TArray<UMetaHumanInstanceEditingSession*> Result;
	for (const TPair<TObjectPtr<UMetaHumanInstance>, TObjectPtr<UMetaHumanInstanceEditingSession>>& Pair : InstanceSessions)
	{
		if (Pair.Value && Pair.Value->IsActive())
		{
			Result.Add(Pair.Value);
		}
	}
	return Result;
}

namespace
{
template <typename HandleType>
HandleType* FindOpenHandle(TArray<TObjectPtr<UMetaHumanSessionHandleBase>>& Handles, EMetaHumanSessionClientKind ClientKind, const FString& ClientLabel)
{
	Handles.RemoveAll([](const TObjectPtr<UMetaHumanSessionHandleBase>& Handle)
	{
		return !Handle || !Handle->IsOpen();
	});
	for (UMetaHumanSessionHandleBase* Handle : Handles)
	{
		if (Handle->GetClientKind() == ClientKind && Handle->GetClientLabel() == ClientLabel)
		{
			return CastChecked<HandleType>(Handle);
		}
	}
	return nullptr;
}
}

UMetaHumanCollectionSessionHandle* UMetaHumanCollectionEditingSubsystem::OpenCollectionSession(UMetaHumanCollection* Collection, const FString& ClientLabel)
{
	if (!IsValidScriptClientLabel(ClientLabel))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("OpenCollectionSession: provide a client label that identifies you to the user, e.g. your agent name. It must not be empty or start with '<'."));
		return nullptr;
	}
	return OpenCollectionSessionHandle(Collection, EMetaHumanSessionClientKind::Script, ClientLabel);
}

UMetaHumanInstanceSessionHandle* UMetaHumanCollectionEditingSubsystem::OpenInstanceSession(UMetaHumanInstance* Instance, const FString& ClientLabel)
{
	if (!IsValidScriptClientLabel(ClientLabel))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("OpenInstanceSession: provide a client label that identifies you to the user, e.g. your agent name. It must not be empty or start with '<'."));
		return nullptr;
	}
	return OpenInstanceSessionHandle(Instance, EMetaHumanSessionClientKind::Script, ClientLabel);
}

UMetaHumanCollectionSessionHandle* UMetaHumanCollectionEditingSubsystem::OpenCollectionSessionHandle(UMetaHumanCollection* Collection, EMetaHumanSessionClientKind ClientKind, const FString& ClientLabel)
{
	UMetaHumanCollectionEditingSession* Session = FindOrCreateCollectionSession(Collection);
	if (!Session)
	{
		return nullptr;
	}
	UMetaHumanCollectionSessionHandle* Handle = FindOpenHandle<UMetaHumanCollectionSessionHandle>(Session->Handles, ClientKind, ClientLabel);
	if (!Handle)
	{
		Handle = NewObject<UMetaHumanCollectionSessionHandle>(GetTransientPackage());
		Handle->Session = Session;
		Handle->ClientKind = ClientKind;
		Handle->ClientLabel = ClientLabel;
		Handle->bOpen = true;
		Session->Handles.Add(Handle);
	}
	Session->NoteHandleCall(Handle);
	return Handle;
}

UMetaHumanInstanceSessionHandle* UMetaHumanCollectionEditingSubsystem::OpenInstanceSessionHandle(UMetaHumanInstance* Instance, EMetaHumanSessionClientKind ClientKind, const FString& ClientLabel)
{
	UMetaHumanInstanceEditingSession* Session = FindOrCreateInstanceSession(Instance);
	if (!Session)
	{
		return nullptr;
	}
	UMetaHumanInstanceSessionHandle* Handle = FindOpenHandle<UMetaHumanInstanceSessionHandle>(Session->Handles, ClientKind, ClientLabel);
	if (!Handle)
	{
		Handle = NewObject<UMetaHumanInstanceSessionHandle>(GetTransientPackage());
		Handle->Session = Session;
		Handle->ClientKind = ClientKind;
		Handle->ClientLabel = ClientLabel;
		Handle->bOpen = true;
		Session->Handles.Add(Handle);
	}
	Session->NoteHandleCall(Handle);
	return Handle;
}

UMetaHumanInstanceEditingSession* UMetaHumanCollectionEditingSubsystem::FindOrCreateInstanceSession(UMetaHumanInstance* Instance)
{
	RegisterTransactionCallbacks();
	if (!IsValid(Instance) || Instance->IsTemplate() || Instance->GetOutermost() == GetTransientPackage())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Provide a valid, persistent MetaHuman Instance asset, not a transient object, class default or archetype."));
		return nullptr;
	}
	if (Instance->GetTypedOuter<UMetaHumanCollection>())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("A Collection-owned Instance shares its Collection workspace. Use open_collection_session(collection, label).get_staged_instance()."));
		return nullptr;
	}
	if (!Instance->IsAsset())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' isn't an asset. Editing sessions only edit MetaHuman Instance assets."), *Instance->GetPathName()));
		return nullptr;
	}
	if (TObjectPtr<UMetaHumanInstanceEditingSession>* Existing = InstanceSessions.Find(Instance))
	{
		if ((*Existing) && (*Existing)->IsActive())
		{
			return *Existing;
		}
		InstanceSessions.Remove(Instance);
	}
	// Transactional so that transactions can record and restore the session's state with its staging.
	UMetaHumanInstanceEditingSession* Session = NewObject<UMetaHumanInstanceEditingSession>(this, NAME_None, RF_Transactional);
	Session->Initialize(Instance);
	if (bUndoRedoInProgress)
	{
		Session->BeginUndoRedo();
	}
	TakeUnreportedReleasedStagingWrites(*Session);
	InstanceSessions.Add(Instance, Session);
	return Session;
}

UMetaHumanCollectionEditingSession* UMetaHumanCollectionEditingSubsystem::FindOrCreateCollectionSession(UMetaHumanCollection* Collection)
{
	RegisterTransactionCallbacks();
	if (!IsValid(Collection) || Collection->GetOutermost() == GetTransientPackage() || Collection->IsTemplate())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Provide a valid, persistent MetaHuman Collection asset, not a transient object, class default or archetype."));
		return nullptr;
	}
	if (!Collection->IsAsset())
	{
		// E.g. a MetaHuman Character's Collection, which the Character editor owns
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' isn't an asset. Editing sessions only edit MetaHuman Collection assets; a MetaHuman Character's Collection is edited directly."), *Collection->GetPathName()));
		return nullptr;
	}

	if (TObjectPtr<UMetaHumanCollectionEditingSession>* Existing = Sessions.Find(Collection))
	{
		if ((*Existing) && (*Existing)->IsActive())
		{
			return *Existing;
		}
		Sessions.Remove(Collection);
	}

	// Transactional so that transactions can record and restore the session's state with its staging.
	UMetaHumanCollectionEditingSession* Session = NewObject<UMetaHumanCollectionEditingSession>(this, NAME_None, RF_Transactional);
	Session->Initialize(Collection);
	if (bUndoRedoInProgress)
	{
		Session->BeginUndoRedo();
	}
	TakeUnreportedReleasedStagingWrites(*Session);
	Sessions.Add(Collection, Session);
	return Session;
}

void UMetaHumanCollectionEditingSubsystem::TakeUnreportedReleasedStagingWrites(UMetaHumanEditingSessionBase& Session)
{
	TArray<FString> Writes;
	if (UnreportedReleasedStagingWrites.RemoveAndCopyValue(Session.GetSourceAsset(), Writes))
	{
		Session.UnreportedExternalWrites.Append(MoveTemp(Writes));
	}
}

UMetaHumanEditingSessionBase* UMetaHumanCollectionEditingSubsystem::FindActiveSession(const UObject* SourceAsset) const
{
	UMetaHumanEditingSessionBase* Session = nullptr;
	if (const UMetaHumanCollection* Collection = Cast<UMetaHumanCollection>(SourceAsset))
	{
		const TObjectPtr<UMetaHumanCollectionEditingSession>* Found = Sessions.Find(Collection);
		Session = Found ? Found->Get() : nullptr;
	}
	else if (const UMetaHumanInstance* Instance = Cast<UMetaHumanInstance>(SourceAsset))
	{
		const TObjectPtr<UMetaHumanInstanceEditingSession>* Found = InstanceSessions.Find(Instance);
		Session = Found ? Found->Get() : nullptr;
	}
	return Session && Session->IsActive() ? Session : nullptr;
}

#undef LOCTEXT_NAMESPACE
