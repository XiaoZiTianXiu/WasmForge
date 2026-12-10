// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "Templates/ValueOrError.h"
#include "MetaHumanCollectionEditingSubsystem.generated.h"

class FPackageReloadedEvent;
class UMetaHumanCollection;
class UMetaHumanCollectionEditingSession;
class UMetaHumanCollectionSessionHandle;
class UMetaHumanEditingSessionBase;
class UMetaHumanInstance;
class UMetaHumanInstanceEditingSession;
class UMetaHumanInstanceSessionHandle;
class UTransBuffer;
struct FTransactionContext;
enum class EMetaHumanSessionClientKind : uint8;
enum class EPackageReloadPhase : uint8;
enum class ETransactionStateEventType : uint8;

/** Authoritative registry: the editor and Python obtain the same workspace for each asset. */
UCLASS()
class METAHUMANCHARACTERPALETTEEDITOR_API UMetaHumanCollectionEditingSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/**
	 * Open this script client's handle to the Collection's shared session, creating the session if needed.
	 * Idempotent per client label: returns the existing handle while it's open. Call this at the start of
	 * every script execution. See UMetaHumanSessionHandleBase.
	 *
	 * The label identifies the client to the user, e.g. the agent's name. It must not be empty or start with '<'.
	 */
	UFUNCTION(meta = (PythonCallable))
	UMetaHumanCollectionSessionHandle* OpenCollectionSession(UMetaHumanCollection* Collection, const FString& ClientLabel);

	/** Open this script client's handle to the Instance's shared session. See OpenCollectionSession. */
	UFUNCTION(meta = (PythonCallable))
	UMetaHumanInstanceSessionHandle* OpenInstanceSession(UMetaHumanInstance* Instance, const FString& ClientLabel);

	/** Native form of OpenCollectionSession for any client kind. Logs and returns null on failure. */
	UMetaHumanCollectionSessionHandle* OpenCollectionSessionHandle(UMetaHumanCollection* Collection, EMetaHumanSessionClientKind ClientKind, const FString& ClientLabel);
	UMetaHumanInstanceSessionHandle* OpenInstanceSessionHandle(UMetaHumanInstance* Instance, EMetaHumanSessionClientKind ClientKind, const FString& ClientLabel);

	/**
	 * Unpack the built assets of a clean, committed Production Collection into their own packages. Refuses
	 * while the Collection's session has unapplied edits or is busy. Doesn't create a session.
	 */
	UFUNCTION(meta = (PythonCallable))
	bool UnpackCollection(UMetaHumanCollection* Collection);

	TValueOrError<void, FText> TryUnpackCollection(UMetaHumanCollection* Collection);

	/** Returns the active session for the Collection, or null. Never creates a session. */
	UFUNCTION(meta = (PythonCallable))
	UMetaHumanCollectionEditingSession* FindCollectionSession(UMetaHumanCollection* Collection) const;

	/** Returns the active session for the Instance, or null. Never creates a session. */
	UFUNCTION(meta = (PythonCallable))
	UMetaHumanInstanceEditingSession* FindInstanceSession(UMetaHumanInstance* Instance) const;

	UFUNCTION(meta = (PythonCallable))
	TArray<UMetaHumanCollectionEditingSession*> GetActiveCollectionSessions() const;

	UFUNCTION(meta = (PythonCallable))
	TArray<UMetaHumanInstanceEditingSession*> GetActiveInstanceSessions() const;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Release the asset's session regardless of its handles, closing them. Keeps a dirty session unless discarding. */
	void ReleaseCollectionSession(UMetaHumanCollection* Collection, bool bDiscardUnappliedEdits);
	void ReleaseInstanceSession(UMetaHumanInstance* Instance, bool bDiscardUnappliedEdits);

private:
	friend class UMetaHumanEditingSessionBase;

	UMetaHumanCollectionEditingSession* FindOrCreateCollectionSession(UMetaHumanCollection* Collection);
	UMetaHumanInstanceEditingSession* FindOrCreateInstanceSession(UMetaHumanInstance* Instance);
	UMetaHumanEditingSessionBase* FindActiveSession(const UObject* SourceAsset) const;

	/** Moves writes to released staging of the session's asset into the session, for its script handles to report. */
	void TakeUnreportedReleasedStagingWrites(UMetaHumanEditingSessionBase& Session);

	/** Release the session if it has no open handle and no unapplied edits. */
	void ReleaseSessionIfUnused(UMetaHumanEditingSessionBase* Session);
	void OnPreGarbageCollect();
	void OnObjectPropertyChanged(UObject* ChangedObject, struct FPropertyChangedEvent& Event);
	void OnObjectTransacted(UObject* ChangedObject, const class FTransactionObjectEvent& Event);
	void RegisterTransactionCallbacks();
	void OnTransactionStateChanged(const FTransactionContext& Context, ETransactionStateEventType State);
	void ReconcileTransactedSourceObjects();
	void OnAssetsPreDelete(const TArray<UObject*>& Objects);
	void OnPackageReloaded(EPackageReloadPhase Phase, FPackageReloadedEvent* Event);
	FDelegateHandle AssetsPreDeleteHandle;
	FDelegateHandle PackageReloadedHandle;
	FDelegateHandle PropertyChangedHandle;
	FDelegateHandle ObjectTransactedHandle;
	FDelegateHandle TransactionStateChangedHandle;
	FDelegateHandle PostEngineInitHandle;
	FDelegateHandle PreGarbageCollectHandle;
	bool bUndoRedoInProgress = false;

	UPROPERTY(Transient)
	TWeakObjectPtr<UTransBuffer> TransactionBuffer;

	UPROPERTY(Transient)
	TSet<TWeakObjectPtr<UMetaHumanCollection>> TransactedSourceCollections;

	UPROPERTY(Transient)
	TSet<TWeakObjectPtr<UMetaHumanCollection>> TransactedDefaultInstanceCollections;

	UPROPERTY(Transient)
	TSet<TWeakObjectPtr<UObject>> TransactedSourceObjects;

	UPROPERTY(Transient)
	TMap<TObjectPtr<UMetaHumanCollection>, TObjectPtr<UMetaHumanCollectionEditingSession>> Sessions;

	UPROPERTY(Transient)
	TMap<TObjectPtr<UMetaHumanInstance>, TObjectPtr<UMetaHumanInstanceEditingSession>> InstanceSessions;

	// Writes to staging of released sessions, by source asset, while the asset has no active session to report them.
	TMap<TWeakObjectPtr<UObject>, TArray<FString>> UnreportedReleasedStagingWrites;
};
