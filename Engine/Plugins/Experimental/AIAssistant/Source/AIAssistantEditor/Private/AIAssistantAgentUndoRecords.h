// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Misc/TransactionCommon.h"
#include "Templates/UniquePtr.h"
#include "UObject/GCObject.h"
#include "UObject/ObjectKey.h"
#include "UObject/ObjectPtr.h"

namespace UE::AIAssistant
{

/** Outcome of attempting to restore a single agent undo record. */
enum class EAgentRecordRestoreOutcome : uint8
{
	/** The object's pre-capture state was applied. */
	Restored,
	/** An object created during the capture window was destroyed. */
	DestroyedCreated,
	/**
	 * The record failed validation (unresolvable object, dead class, or a
	 * pre-state captured from a garbage object); nothing was applied.
	 */
	SkippedInvalid,
	/**
	 * A capture made after this one (by another entry, a capturing call, or
	 * work kept for good) still holds the object, so this pre-state would put
	 * back a value that capture has yet to undo; nothing was applied.
	 */
	SkippedSuperseded,
	/** The object's class is excluded from restore (identity-only record); nothing was applied. */
	SkippedExcluded,
	/** A deleted actor/component whose level membership can't be revived here; left removed. */
	SkippedDeletedWorldObject,
};

/** Restore report for one record. */
struct FAgentRecordRestoreReport
{
	/** Full path of the recorded object at capture time. */
	FString ObjectPath;

	/** What happened to the record during restore. */
	EAgentRecordRestoreOutcome Outcome = EAgentRecordRestoreOutcome::SkippedInvalid;
};

/**
 * For each object a set of stores holds a restorable record for, the newest
 * capture sequence among those records.
 */
using FAgentHeldCaptures = TMap<const UObject*, uint64>;

/**
 * Take the next capture sequence. Every store and created-object tracker draws
 * from this one counter, so comparing two records' sequences tells which
 * captured its object first, whichever calls or entries hold them. Overlapping
 * calls finish in a different order from the one they captured in, so nothing
 * else records that order. Game thread only.
 *
 * @return A sequence greater than every one returned before it.
 */
uint64 AllocateAgentCaptureSequence();

/**
 * Reinstancing-safe undo records for one agent capture window (a single tool call).
 *
 * Unlike engine FTransaction records - whose binary snapshots and raw
 * array-delta pointers go stale when a Blueprint class is reinstanced - records
 * here store identity through UE::Transaction::FPersistentObjectRef and object
 * state with always-tagged serialization, so a restore matches properties by
 * name against the object's *current* class layout. Restore never deserializes
 * into an object that fails validation; a record that cannot be safely applied
 * is skipped and reported instead of crashing.
 *
 * World-structure classes (UWorld/ULevel/UModel) are captured identity-only and
 * never restored; applying stale snapshots to them is unsafe regardless of
 * reinstancing (render-resource coupling).
 *
 * The store keeps hard references to recorded objects (FGCObject) so objects
 * deleted during the window can be resurrected on restore. That only holds
 * until the next GC pass: garbage elimination destroys a garbage-flagged
 * object despite the hard reference, after which the record is reported as
 * unresolvable and skipped. Reviving a deleted
 * actor or component is not supported - their level membership lives on the
 * excluded world-structure classes, so such records are reported, not revived;
 * a created actor or component is destroyed through the editor's actor/component
 * teardown so it is not left registered with the scene until GC. A record
 * captured while its object was garbage is never deserialized: a still-garbage
 * object already matches it (reported restored), and one alive at restore is
 * skipped - Blueprint reinstancing transiently marks replacement objects
 * garbage while they are captured, so such snapshots cannot be applied or
 * acted on safely.
 *
 * Objects a UE::ToolsetRegistry::IUndoCaptureParticipant claims as derived
 * editor state are neither captured nor marked created: their owner rebuilds
 * them from the asset, so only the asset is rolled back. All methods must be
 * called on the game thread.
 */
class FAgentUndoRecordStore final : public FGCObject
{
public:
	FAgentUndoRecordStore();

	/**
	 * Construct a store with additional excluded classes on top of the built-in
	 * world-structure exclusions.
	 *
	 * @param InExtraExcludedClasses Classes (and their subclasses) whose
	 *        instances are captured identity-only and never restored. The store
	 *        holds a GC reference to them, so Blueprint-generated classes are
	 *        safe to pass.
	 */
	explicit FAgentUndoRecordStore(TArray<const UClass*> InExtraExcludedClasses);

	virtual ~FAgentUndoRecordStore() override = default;

	FAgentUndoRecordStore(const FAgentUndoRecordStore&) = delete;
	FAgentUndoRecordStore& operator=(const FAgentUndoRecordStore&) = delete;

	/**
	 * Capture a record of the object's current state. Only the first capture
	 * per object takes a snapshot (the pre-state must predate the mutation);
	 * later calls for the same object only mark it as touched again, which is
	 * what another store's restore is checked against.
	 *
	 * @param Object Object about to be modified. Null and derived editor state
	 *        are ignored.
	 * @return true if a new record was captured; false for repeats and ignored objects.
	 */
	bool CaptureObject(UObject* Object);

	/**
	 * Mark an object as created during the capture window. Restoring a created
	 * object destroys it rather than applying a pre-state, because it had none:
	 * the state it is being returned to is not existing, and no edit made to it
	 * since spares it. The destruction does not go through the transaction
	 * buffer, so anything built on the object goes with it. Three things do
	 * spare it, all reported rather than applied: an excluded class, an object
	 * already collected, and one another capture still holds - the object itself
	 * captured later, or anything inside it, which the teardown would take too.
	 *
	 * @param Object Newly created object. Null and derived editor state are
	 *        ignored.
	 * @param CreationSequence Capture sequence taken when the object was
	 *        created, which can be well before it is marked. An existing record
	 *        for the object keeps whichever of the two sequences is older.
	 */
	void MarkCreated(UObject* Object, uint64 CreationSequence);

	/**
	 * Restore every record, newest capture first. Each record is validated
	 * before anything is applied; records that cannot be applied safely are
	 * skipped and reported. Nothing that happened to an object after the fact
	 * is weighed: a property change is reverted and a created object destroyed
	 * whatever state it is in, so a hand edit made in between is overwritten
	 * without being reported as anything other than a restore. That is the
	 * intended trade - refusing such edits belongs at the point they are made,
	 * not at rollback - but nothing refuses them yet.
	 *
	 * @return One report per record, in restore order.
	 */
	TArray<FAgentRecordRestoreReport> RestoreAll();

	/**
	 * Restore every record of several stores together, newest capture first
	 * across all of them, as RestoreAll does for one. Restoring the stores one
	 * after another instead would end on the pre-state of whichever store went
	 * last, which for overlapping calls is not the oldest.
	 *
	 * @param Stores Stores to restore. Null entries are ignored.
	 * @return One report per record, in restore order.
	 */
	static TArray<FAgentRecordRestoreReport> RestoreAllNewestFirst(
		TConstArrayView<FAgentUndoRecordStore*> Stores);

	/**
	 * Add every restorable recorded object that still resolves, with the
	 * sequence of this store's latest touch of it, for a caller deciding which
	 * records another store's restore would overwrite. An object already in
	 * the map keeps the newer of the two sequences. Excluded classes are left
	 * out: their records are identity-only and never restored, so they hold no
	 * state such a restore could overwrite.
	 *
	 * @param OutHeldCaptures Map the objects are added to.
	 */
	void AppendHeldCaptures(FAgentHeldCaptures& OutHeldCaptures) const;

	/**
	 * Refuse to restore the records whose objects some other holder - an
	 * entry, a call still capturing, or work kept for good - touched after this
	 * record's capture. Restore reports them as SkippedSuperseded rather than
	 * putting back a value that holder has yet to undo. A record for a created
	 * object is also blocked by any capture of an object inside it, whenever
	 * it was taken, since destroying the object takes its inners down with it.
	 * Otherwise a record captured after the holder's last touch is left alone:
	 * the holder's edits are already in its pre-state.
	 *
	 * @param HeldCaptures Objects other holders captured, with the newest
	 *        sequence any of them touched each at. Objects this store holds no
	 *        record for, and no created record's inner, are ignored.
	 */
	void BlockSupersededRestores(const FAgentHeldCaptures& HeldCaptures);

	/** @return Number of recorded objects. */
	int32 Num() const;

	/** @return true if no objects are recorded. */
	bool IsEmpty() const;

	/** Discard all records and release object references. */
	void Reset();

	/**
	 * Check whether instances of a class are excluded from restore.
	 *
	 * @param Class Class to test; subclasses of an excluded class are excluded.
	 * @return true if instances are captured identity-only.
	 */
	bool IsClassExcluded(const UClass* Class) const;

	/**
	 * Long package names of the packages the recorded objects belong to, for
	 * pending-file reporting. Transient and script packages are excluded.
	 *
	 * @return Unique long package names (e.g. "/Game/Maps/MyMap").
	 */
	TSet<FString> GetTouchedPackageNames() const;

	/**
	 * Assets the recorded objects belong to, for telling undo capture
	 * participants what a rollback restored. Each recorded object maps to the
	 * top-level object of its package, kept only when that object is an asset.
	 *
	 * @return Unique assets, in the order first recorded.
	 */
	TArray<UObject*> GetTouchedAssets() const;

	/**
	 * Repoint records at replacement instances after a Blueprint reinstance,
	 * the same fixup UTransBuffer applies to its own records. Tagged pre-states
	 * still apply cleanly afterwards because properties match by name against
	 * the replacement's class layout.
	 *
	 * @param OldToNewInstances The reinstancer's old-to-new instance map.
	 * @return Number of records that now point at a replacement instance.
	 */
	int32 RemapReinstancedObjects(const TMap<UObject*, UObject*>& OldToNewInstances);

	/** @return Approximate bytes of serialized record state, for queue budgets. */
	SIZE_T GetApproximateSizeBytes() const;

	/**
	 * Check whether the store keeps alive an object that is about to be torn
	 * down, or anything inside it, so the caller can release the store before
	 * the garbage collection that must take the object. Answered from exactly
	 * the references the store reports to the garbage collector.
	 *
	 * @param Outer Object being torn down, such as the world of a removed sublevel.
	 * @return true if any reference is Outer itself or an object inside it.
	 */
	bool HoldsAnyObjectWithin(const UObject& Outer);

	//~ Begin FGCObject Interface.
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;
	//~ End FGCObject Interface.

private:
	/** Identity, tagged pre-state, and restore metadata for one object. */
	struct FAgentObjectRecord
	{
		/** Reinstance-remappable reference to the recorded object. */
		UE::Transaction::FPersistentObjectRef ObjectRef;

		/** Identity and pending-kill state at capture time. */
		UE::Transaction::FSerializedObjectInfo Info;

		/** Full path at capture time, for reports and logging. */
		FString ObjectPathAtCapture;

		/** Owning long package name at capture time; empty for transient/script. */
		FString PackageNameAtCapture;

		/** Tagged serialized state at capture time (empty for excluded classes). */
		UE::Transaction::FSerializedObject PreState;

		/**
		 * When the object was first captured, or created for a created record,
		 * from AllocateAgentCaptureSequence. Dates the pre-state, so it decides
		 * whether this record is blocked and where it falls in restore order.
		 */
		uint64 CaptureSequence = 0;

		/**
		 * When this store last touched the object. A store holds the object as
		 * of its latest edit, so this is what another store's restore is
		 * checked against.
		 */
		uint64 LastTouchSequence = 0;

		/** Object was created inside the capture window; restore destroys it. */
		bool bCreatedInWindow = false;

		/** A later capture still holds the object; do not restore this record. */
		bool bSupersededElsewhere = false;

		/** Class is excluded from restore; the record is identity-only. */
		bool bExcluded = false;
	};

	/** Create a record capturing the object's identity, index it, and append it. */
	FAgentObjectRecord& AddRecord(UObject& Object, uint64 CaptureSequence);

	/** Restore one record; never applies state to an object that fails validation. */
	FAgentRecordRestoreReport RestoreRecord(FAgentObjectRecord& Record);

	/** Find an existing record for the object, or null. */
	FAgentObjectRecord* FindRecord(const UObject* Object);

	/** Records in capture order. */
	TArray<TUniquePtr<FAgentObjectRecord>> Records;

	/** First-touch dedup: object to index into Records. */
	TMap<FObjectKey, int32> RecordIndexByObject;

	/** Classes (with subclasses) never restored; GC-referenced by this store. */
	TArray<TObjectPtr<const UClass>> ExcludedClasses;
};

} // namespace UE::AIAssistant
