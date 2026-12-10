// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Editor/Transactor.h"
#include "Templates/SharedPointer.h"
#include "UObject/UObjectArray.h"
#include "UObject/WeakObjectPtr.h"

namespace UE::AIAssistant
{

class FAgentUndoRecordStore;

/**
 * Transaction that tees every object save into a reinstancing-safe record
 * store before delegating to the engine implementation.
 *
 * The engine records this transaction accumulates are used only for
 * bookkeeping (nesting, ContainsObject, GetTransactionObjects); they are never
 * applied, so their binary snapshots are inert. Rollback of the captured
 * changes goes through FAgentUndoRecordStore::RestoreAll, whose tagged records
 * survive Blueprint reinstancing.
 */
class FAgentCaptureTransaction final : public FTransaction
{
public:
	/**
	 * Construct a capture transaction.
	 *
	 * @param InContext Session context passed through to FTransaction.
	 * @param InTitle Display title passed through to FTransaction.
	 * @param bInFlip Whether the base transaction records flip state; passed
	 *        through to FTransaction (the buffer's BeginInternal passes true).
	 */
	explicit FAgentCaptureTransaction(
		const TCHAR* InContext = nullptr,
		const FText& InTitle = FText(),
		bool bInFlip = false)
		: FTransaction(InContext, InTitle, bInFlip)
	{
	}

	/**
	 * Wire the record store that receives safe records for every saved object.
	 *
	 * Held weakly, so a transaction that outlives the store stops teeing rather
	 * than writing through a dangling pointer. That is a backstop, not the
	 * mechanism: a committed window's store lives on in its queued entry, so a
	 * transaction still wired to it there would go on adding records to a tool
	 * call that has already finished. What stops the tee is the buffer clearing
	 * it, which reaches the transactions the buffer holds.
	 *
	 * @param InRecordStore Store to capture into; empty to disable the tee.
	 */
	void SetRecordStore(TWeakPtr<FAgentUndoRecordStore> InRecordStore)
	{
		RecordStore = MoveTemp(InRecordStore);
	}

	//~ Begin ITransaction Interface.
	virtual void SaveObject(UObject* Object) override;
	virtual void SaveArray(
		UObject* Object, FScriptArray* Array, int32 Index, int32 Count, int32 Oper,
		int32 ElementSize, uint32 ElementAlignment, STRUCT_DC DefaultConstructor,
		STRUCT_AR Serializer, STRUCT_DTOR Destructor) override;
	virtual void StoreUndo(UObject* Object, TUniquePtr<FChange> UndoChange) override;
	//~ End ITransaction Interface.

private:
	/** Store receiving safe records, for as long as its call still owns it. */
	TWeakPtr<FAgentUndoRecordStore> RecordStore;
};

/**
 * Tracks transactional objects created while this tracker's buffer is the
 * editor's, so a rollback can destroy them (a created object has no pre-state
 * to restore).
 *
 * Several trackers listen at once and every one sees every creation, so the
 * installed buffer is what decides whose creation it is: a tracker whose buffer
 * is not installed records nothing, and a rollback leaves those objects alone.
 * Registration is scoped to the tracker's lifetime. Loaded objects, transient
 * objects, and objects created off the game thread are ignored - they are not
 * agent world edits. When a Blueprint reinstance replaces instances,
 * HandleObjectsReinstanced keeps tracking consistent: a replacement counts as
 * created only if the instance it replaced was tracked.
 */
class FAgentCreatedObjectTracker final : public FUObjectArray::FUObjectCreateListener
{
public:
	/**
	 * Track objects created while a given buffer is the editor's.
	 *
	 * @param InOwningBuffer Buffer whose installs this tracker claims creations
	 *        for. Several calls can be capturing at once and every tracker sees
	 *        every creation, so which buffer is installed is what tells them
	 *        apart. Null claims none.
	 */
	explicit FAgentCreatedObjectTracker(const UTransactor* InOwningBuffer);

	virtual ~FAgentCreatedObjectTracker() override;

	FAgentCreatedObjectTracker(const FAgentCreatedObjectTracker&) = delete;
	FAgentCreatedObjectTracker& operator=(const FAgentCreatedObjectTracker&) = delete;

	//~ Begin FUObjectCreateListener Interface.
	virtual void NotifyUObjectCreated(const UObjectBase* Object, int32 Index) override;
	virtual void OnUObjectArrayShutdown() override;
	//~ End FUObjectCreateListener Interface.

	/**
	 * Reconcile tracking after a Blueprint reinstance. Replacement instances
	 * the reinstancer created are untracked unless the instance they replaced
	 * was itself created during the window, in which case tracking transfers.
	 *
	 * @param OldToNewInstances The reinstancer's old-to-new instance map.
	 */
	void HandleObjectsReinstanced(const TMap<UObject*, UObject*>& OldToNewInstances);

	/**
	 * Mark surviving tracked objects as created in the given store and clear
	 * the tracked set. Objects that died during the window, non-transactional
	 * objects, transient objects, loaded objects, and defaults/archetypes are
	 * skipped.
	 *
	 * @param Store Store that receives the created-object records.
	 */
	void FlushTo(FAgentUndoRecordStore& Store);

private:
	/** Stop listening for object creation. */
	void Unregister();

	/** Buffer whose installs this tracker claims creations for. */
	const UTransactor* OwningBuffer = nullptr;

	/**
	 * Objects created while this tracker's buffer was installed, with the
	 * capture sequence taken as each was created. Flushing happens later, after
	 * other calls may have captured the same objects, so the sequence has to be
	 * taken here.
	 */
	TMap<FWeakObjectPtr, uint64> CreatedObjects;

	/** Whether the create listener is currently registered. */
	bool bRegistered = false;
};

} // namespace UE::AIAssistant
