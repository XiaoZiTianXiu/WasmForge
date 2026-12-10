// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ClusterConfiguration/DisplayClusterConfiguratorIdentityTracker.h"

#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_Viewport.h"
#include "DisplayClusterConfiguratorLog.h"

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "Misc/Change.h"
#include "Misc/ITransaction.h"
#include "Misc/TextBuffer.h"
#include "Templates/UniquePtr.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace UE::DisplayClusterConfiguratorClusterUtils::Private
{
	/** Undo or redo is being applied when objects are restored, so nothing may be recorded or dirtied. */
	constexpr ERenameFlags IdentityRenameFlags = REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty | REN_AllowPackageLinkerMismatch;

	/** Where an object lives, and whether it is transient there. */
	struct FObjectSlot
	{
		TObjectPtr<UObject> Object;
		TObjectPtr<UObject> Outer;
		FName Name;
		bool bTransient = false;
	};

	/** A cluster node's Viewports map. */
	struct FViewportsMap
	{
		TObjectPtr<UDisplayClusterConfigurationClusterNode> Node;
		TMap<FString, TObjectPtr<UDisplayClusterConfigurationViewport>> Viewports;
	};

	/** Object slots and maps of a cluster's nodes and viewports at one point in time. */
	struct FIdentitySnapshot
	{
		TArray<FObjectSlot> Slots;

		TObjectPtr<UDisplayClusterConfigurationCluster> Cluster;
		TMap<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>> Nodes;
		TArray<FViewportsMap> ViewportsMaps;

		/** Only set on the state before an operation: the objects the operation created, which undo moves out of the cluster. */
		TArray<TObjectPtr<UObject>> CreatedObjects;

		void AddSlot(UObject* Object);
		void Capture(UDisplayClusterConfigurationCluster* InCluster);
		void Restore() const;
		void AddReferencedObjects(FReferenceCollector& Collector);

		/** Bytes allocated by the containers, for the undo buffer's memory accounting. */
		SIZE_T GetAllocatedSize() const;
	};

	void FIdentitySnapshot::AddSlot(UObject* Object)
	{
		if (IsValid(Object) && !Slots.ContainsByPredicate([Object](const FObjectSlot& Slot) { return Slot.Object == Object; }))
		{
			Slots.Add({ Object, Object->GetOuter(), Object->GetFName(), Object->HasAnyFlags(RF_Transient) });
		}
	}

	void FIdentitySnapshot::Capture(UDisplayClusterConfigurationCluster* InCluster)
	{
		// [UE-386933] Key -> nullptr entries left by older sessions are copied as they are.
		Cluster = InCluster;
		Nodes = InCluster->Nodes;

		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodePair : InCluster->Nodes)
		{
			UDisplayClusterConfigurationClusterNode* Node = NodePair.Value;
			if (!IsValid(Node))
			{
				continue;
			}

			AddSlot(Node);
			ViewportsMaps.Add({ Node, Node->Viewports });

			for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& ViewportPair : Node->Viewports)
			{
				AddSlot(ViewportPair.Value);
			}
		}
	}

	void FIdentitySnapshot::Restore() const
	{
		// Undo leaves the objects an operation created where they are. A record of an earlier transaction that finds its object
		// by a name one of them now holds would load into it instead, so move them to the transient package. Objects inside
		// another created object move with it.
		for (UObject* Object : CreatedObjects)
		{
			if (Object && Object->GetOuter() != GetTransientPackage() && !CreatedObjects.Contains(Object->GetOuter()))
			{
				UE_LOGF(DisplayClusterConfiguratorLog, Verbose, "Moving '%ls' out of the cluster.", *Object->GetPathName());

				Object->Rename(nullptr, GetTransientPackage(), IdentityRenameFlags);
				Object->SetFlags(RF_Transient);
			}
		}

		for (const FObjectSlot& Slot : Slots)
		{
			UObject* Object = Slot.Object;
			UObject* Outer = Slot.Outer;
			if (!Object || !IsValid(Outer))
			{
				continue;
			}

			// Every object in a snapshot was alive. Undo marks the objects an operation created as garbage, and redo brings them
			// back through a record that finds them by name path, which misses once another undo has moved them.
			if (!IsValid(Object))
			{
				UE_LOGF(DisplayClusterConfiguratorLog, Verbose, "Bringing back '%ls'.", *Object->GetPathName());
				Object->ClearGarbage();
			}

			if (Object->GetOuter() != Outer || Object->GetFName() != Slot.Name)
			{
				if (UObject* Occupant = StaticFindObjectFast(nullptr, Outer, Slot.Name); Occupant && Occupant != Object)
				{
					// Two tracked objects recorded in the same slot means the snapshot was taken from a broken state, so leave both alone.
					const FObjectSlot* OccupantSlot = Slots.FindByPredicate([Occupant](const FObjectSlot& Other) { return Other.Object == Occupant; });
					if (OccupantSlot && OccupantSlot->Outer == Outer && OccupantSlot->Name == Slot.Name)
					{
						UE_LOGF(DisplayClusterConfiguratorLog, Warning,
							"Cannot restore '%ls' to '%ls.%ls' on undo/redo: '%ls' is recorded in the same place.",
							*Object->GetPathName(), *Outer->GetPathName(), *Slot.Name.ToString(), *Occupant->GetPathName());

						continue;
					}

					// The occupant was left there by another operation, or is a tracked object that has not been moved to its own
					// slot yet. Either way, give it a unique name in the same outer so the slot is free.
					Occupant->Rename(nullptr, nullptr, IdentityRenameFlags);
				}

				UE_LOGF(DisplayClusterConfiguratorLog, Verbose, "Restoring '%ls' to '%ls.%ls'.",
					*Object->GetPathName(), *Outer->GetPathName(), *Slot.Name.ToString());

				Object->Rename(*Slot.Name.ToString(), Outer, IdentityRenameFlags);
			}

			// The configurator flags the objects it parks as transient. Put the recorded flag back, so an object back in the cluster
			// is never left transient.
			if (Slot.bTransient)
			{
				Object->SetFlags(RF_Transient);
			}
			else
			{
				Object->ClearFlags(RF_Transient);
			}
		}

		// Set the maps as they were. The records of the cluster and its nodes cannot be relied on for them: a record finds its
		// object by name path, so it misses a node that has been moved and loads into whatever object holds the name, and it
		// resolves the map values by name too. Every change to these maps goes through the tracked operations.
		if (IsValid(Cluster))
		{
			Cluster->Nodes = Nodes;
		}

		for (const FViewportsMap& ViewportsMap : ViewportsMaps)
		{
			if (IsValid(ViewportsMap.Node))
			{
				ViewportsMap.Node->Viewports = ViewportsMap.Viewports;
			}
		}
	}

	void FIdentitySnapshot::AddReferencedObjects(FReferenceCollector& Collector)
	{
		for (FObjectSlot& Slot : Slots)
		{
			Collector.AddReferencedObject(Slot.Object);
			Collector.AddReferencedObject(Slot.Outer);
		}

		Collector.AddReferencedObject(Cluster);
		Collector.AddReferencedObjects(Nodes);

		for (FViewportsMap& ViewportsMap : ViewportsMaps)
		{
			Collector.AddReferencedObject(ViewportsMap.Node);
			Collector.AddReferencedObjects(ViewportsMap.Viewports);
		}

		Collector.AddReferencedObjects(CreatedObjects);
	}

	SIZE_T FIdentitySnapshot::GetAllocatedSize() const
	{
		SIZE_T Size = Slots.GetAllocatedSize() + Nodes.GetAllocatedSize() + ViewportsMaps.GetAllocatedSize() + CreatedObjects.GetAllocatedSize();

		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodePair : Nodes)
		{
			Size += NodePair.Key.GetAllocatedSize();
		}

		for (const FViewportsMap& ViewportsMap : ViewportsMaps)
		{
			Size += ViewportsMap.Viewports.GetAllocatedSize();
			for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& ViewportPair : ViewportsMap.Viewports)
			{
				Size += ViewportPair.Key.GetAllocatedSize();
			}
		}

		return Size;
	}

	/** Restores a snapshot when the transaction is undone, or when it is redone. */
	class FRestoreIdentityChange final : public FCommandChange
	{
	public:
		FRestoreIdentityChange(bool bInRestoreOnUndo, const TSharedRef<FIdentitySnapshot>& InSnapshot)
			: bRestoreOnUndo(bInRestoreOnUndo)
			, Snapshot(InSnapshot)
			// Computed once: the transaction buffer sums the size of every record it holds each time a transaction begins.
			// The undo record is created before the operation runs, so the few created-object pointers added later are not counted.
			, Size(sizeof(FRestoreIdentityChange) + InSnapshot->GetAllocatedSize())
		{
		}

		//~ Begin FChange interface
		virtual void Apply(UObject* Object) override
		{
			if (!bRestoreOnUndo)
			{
				Snapshot->Restore();
			}
		}

		virtual void Revert(UObject* Object) override
		{
			if (bRestoreOnUndo)
			{
				Snapshot->Restore();
			}
		}

		virtual void AddReferencedObjects(FReferenceCollector& Collector) override
		{
			Snapshot->AddReferencedObjects(Collector);
		}

		virtual FString ToString() const override
		{
			return bRestoreOnUndo ? TEXT("Restore nDisplay cluster identity on undo") : TEXT("Restore nDisplay cluster identity on redo");
		}

		/**
		 * Counts towards the undo buffer's memory limit ([Undo] UndoBufferSize), which drops the oldest transactions once it is
		 * exceeded. The objects the snapshot keeps alive are not counted, like the objects the engine's own records keep alive.
		 */
		virtual SIZE_T GetSize() const override
		{
			return Size;
		}
		//~ End FChange interface

	private:
		const bool bRestoreOnUndo;
		TSharedRef<FIdentitySnapshot> Snapshot;
		const SIZE_T Size;
	};

	/** A tracker in scope that stores records, by transaction and cluster. */
	struct FActiveTracker
	{
		const ITransaction* Transaction = nullptr;
		TWeakObjectPtr<const UObject> Cluster;
	};

	/** The trackers in scope that store records. Transactions are game thread only, and so is this. */
	TArray<FActiveTracker>& GetActiveTrackers()
	{
		static TArray<FActiveTracker> ActiveTrackers;
		return ActiveTrackers;
	}

	int32 FindActiveTracker(const ITransaction* Transaction, const TWeakObjectPtr<const UObject>& Cluster)
	{
		return GetActiveTrackers().IndexOfByPredicate([Transaction, &Cluster](const FActiveTracker& Active)
		{
			return Active.Transaction == Transaction && Active.Cluster == Cluster;
		});
	}
}

UE::DisplayClusterConfiguratorClusterUtils::FScopedClusterIdentityTracker::FScopedClusterIdentityTracker(UDisplayClusterConfigurationCluster* InCluster)
{
	// Clusters outside a class default object, such as those of level instances, are recorded by pointer and need no tracking.
	if (!GUndo || !IsValid(InCluster) || !InCluster->IsTemplate(RF_ClassDefaultObject))
	{
		return;
	}

	// A tracker in scope for the same cluster and transaction covers this operation with its own snapshots.
	if (Private::FindActiveTracker(GUndo, InCluster) != INDEX_NONE)
	{
		return;
	}

	Transaction = GUndo;
	Cluster = InCluster;

	Before = MakeShared<Private::FIdentitySnapshot>();
	Before->Capture(InCluster);

	Private::GetActiveTrackers().Add({ Transaction, Cluster });

	// The records are anchored on a private transient object rather than on the cluster: a record anchored on an object
	// the transaction also records would replace that object's entry in the transaction's changed objects and suppress
	// its undo/redo event. One anchor per tracker, kept alive by its records, so a transaction lists one such object per
	// tracker that stored records; the DisplayCluster.UndoRedo spec counts them by class and name. The anchor receives
	// PreEditUndo and PostEditUndo on every undo and redo, which only broadcasts OnObjectModified and OnObjectPropertyChanged
	// for it. UTextBuffer is the smallest concrete class in CoreUObject; UObject itself is abstract and cannot be instanced.
	const FName AnchorName = MakeUniqueObjectName(GetTransientPackage(), UTextBuffer::StaticClass(), TEXT("DisplayClusterIdentityAnchor"));
	UObject* AnchorObject = NewObject<UTextBuffer>(GetTransientPackage(), AnchorName, RF_Transient);
	Anchor = AnchorObject;

	GUndo->StoreUndo(AnchorObject, MakeUnique<Private::FRestoreIdentityChange>(/*bRestoreOnUndo*/ true, Before.ToSharedRef()));
}

UE::DisplayClusterConfiguratorClusterUtils::FScopedClusterIdentityTracker::~FScopedClusterIdentityTracker()
{
	if (!Transaction)
	{
		return;
	}

	const int32 ActiveIndex = Private::FindActiveTracker(Transaction, Cluster);
	if (ensure(ActiveIndex != INDEX_NONE))
	{
		Private::GetActiveTrackers().RemoveAt(ActiveIndex);
	}

	// The redo record goes to the transaction the undo record went to. If that transaction has ended or been cancelled in
	// between, which no caller does, the undo record stands alone and redo falls back to the regular records.
	if (GUndo == Transaction && Cluster.IsValid() && Before.IsValid())
	{
		const TSharedRef<Private::FIdentitySnapshot> After = MakeShared<Private::FIdentitySnapshot>();
		After->Capture(Cluster.Get());

		// Objects in the cluster now that were not there before were created by the operation.
		for (const Private::FObjectSlot& Slot : After->Slots)
		{
			if (!Before->Slots.ContainsByPredicate([&Slot](const Private::FObjectSlot& BeforeSlot) { return BeforeSlot.Object == Slot.Object; }))
			{
				Before->CreatedObjects.Add(Slot.Object);
			}
		}

		// Objects the operation removed or replaced are no longer in the cluster, so add them with the slot they were moved to.
		for (const Private::FObjectSlot& Slot : Before->Slots)
		{
			After->AddSlot(Slot.Object);
		}

		// Same anchor as the undo record. Should it be gone, which nothing does, the transient package keeps redo working.
		UObject* AnchorObject = Anchor.Get();
		if (!ensure(AnchorObject))
		{
			AnchorObject = GetTransientPackage();
		}

		GUndo->StoreUndo(AnchorObject, MakeUnique<Private::FRestoreIdentityChange>(/*bRestoreOnUndo*/ false, After));
	}
}
