// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/DisplayClusterDefaultSubobjectUtils.h"

#include "Misc/DisplayClusterLog.h"

#include "GameFramework/Actor.h"
#include "UObject/Object.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"

namespace UE::DisplayCluster::DefaultSubobjectUtils
{
	namespace Private
	{
		/** An object and the reason it was reported for. */
		using FReportKey = TPair<TObjectKey<UObject>, FName>;

		/**
		 * Objects that already reported a condition, per reason. A half-restored object would otherwise warn on every
		 * PostEditChange or every frame; Multi-User snapshots fire PostEditChange on every drag event.
		 */
		static TSet<FReportKey> ReportedKeys;

		/** Above this many reported objects, keys of objects that no longer exist are dropped. */
		static constexpr int32 PruneThreshold = 64;

		/** Hard cap. Above this many live reported objects the set starts over, and those objects may report once more. */
		static constexpr int32 MaxTrackedObjects = 1024;

		/** Keeps the set bounded. */
		static void PruneDeadKeys()
		{
			if (ReportedKeys.Num() > PruneThreshold)
			{
				for (auto It = ReportedKeys.CreateIterator(); It; ++It)
				{
					if (!It->Key.ResolveObjectPtrEvenIfGarbage())
					{
						It.RemoveCurrent();
					}
				}

				if (ReportedKeys.Num() > MaxTrackedObjects)
				{
					ReportedKeys.Reset();
				}
			}
		}
	}

	bool ReportOnce(const UObject* Object, FName Reason)
	{
		Private::PruneDeadKeys();

		bool bAlreadyReported = false;
		Private::ReportedKeys.Add(Private::FReportKey(TObjectKey<UObject>(Object), Reason), &bAlreadyReported);
		
		return !bAlreadyReported;
	}

	void ForgetReport(const UObject* Object)
	{
		const TObjectKey<UObject> Key(Object);
		for (auto It = Private::ReportedKeys.CreateIterator(); It; ++It)
		{
			if (It->Key == Key)
			{
				It.RemoveCurrent();
			}
		}
	}
}

#if WITH_EDITOR

namespace UE::DisplayCluster::DefaultSubobjectUtils
{
	namespace Private
	{
		struct FRelinkStats
		{
			int32 NumRelinked = 0;
			int32 NumUnresolved = 0;
			int32 NumStale = 0;
		};

		static void RelinkObject(UObject* Object, int32 Depth, int32 MaxDepth, FRelinkStats& Stats)
		{
			const UObject* Archetype = Object->GetArchetype();
			if (!Archetype || Archetype == Object || !Object->GetClass()->IsChildOf(Archetype->GetClass()))
			{
				return;
			}

			for (TFieldIterator<FObjectProperty> PropertyIt(Object->GetClass()); PropertyIt; ++PropertyIt)
			{
				FObjectProperty* Property = *PropertyIt;
				if (Property->IsA<FClassProperty>())
				{
					continue;
				}

				for (int32 ArrayIndex = 0; ArrayIndex < Property->ArrayDim; ++ArrayIndex)
				{
					// Only references that point at a native default subobject on the archetype are candidates.
					const UObject* ArchetypeValue = Property->GetObjectPropertyValue_InContainer(Archetype, ArrayIndex);
					if (!ArchetypeValue || ArchetypeValue->GetOuter() != Archetype || !ArchetypeValue->HasAnyFlags(RF_DefaultSubObject))
					{
						continue;
					}

					if (const UObject* CurrentValue = Property->GetObjectPropertyValue_InContainer(Object, ArrayIndex))
					{
						// Never overwrite a reference. A reference to a garbage object is left for GC to clear; the owners guard against it.
						if (!IsValid(CurrentValue))
						{
							++Stats.NumStale;
							UE_LOGF(LogDisplayClusterGame, Verbose, "RelinkNullDefaultSubobjectReferences: %ls.%ls references the garbage object '%ls'.",
								*Object->GetPathName(), *Property->GetName(), *CurrentValue->GetName());
						}
						continue;
					}

					// Find the surviving default subobject with the same name.
					// Never create, rename or bring back a garbage object: the transaction system owns the liveness of these objects,
					// and a garbage subobject that the undo buffer still holds may be restored by a later undo or remote transaction.
					UObject* Candidate = Object->GetDefaultSubobjectByName(ArchetypeValue->GetFName());
					if (!Candidate || !IsValid(Candidate) || !Candidate->HasAnyFlags(RF_DefaultSubObject) || !Candidate->IsA(Property->PropertyClass))
					{
						++Stats.NumUnresolved;
						UE_LOGF(LogDisplayClusterGame, Verbose, "RelinkNullDefaultSubobjectReferences: no valid default subobject '%ls' for %ls.%ls.",
							*ArchetypeValue->GetName(), *Object->GetPathName(), *Property->GetName());
						continue;
					}

					Property->SetObjectPropertyValue_InContainer(Object, Candidate, ArrayIndex);
					++Stats.NumRelinked;
					UE_LOGF(LogDisplayClusterGame, Verbose, "RelinkNullDefaultSubobjectReferences: %ls.%ls re-linked to '%ls'.",
						*Object->GetPathName(), *Property->GetName(), *Candidate->GetName());
				}
			}

			if (Depth < MaxDepth)
			{
				// Nested default subobjects (e.g. the label component's widget component) hold their own references.
				TArray<UObject*> Children;
				GetObjectsWithOuter(Object, Children, EGetObjectsFlags::None, RF_NoFlags, EInternalObjectFlags::Garbage);
				for (UObject* Child : Children)
				{
					if (IsValid(Child) && Child->HasAnyFlags(RF_DefaultSubObject) && !Child->IsA<AActor>())
					{
						RelinkObject(Child, Depth + 1, MaxDepth, Stats);
					}
				}
			}
		}
	}

	int32 RelinkNullDefaultSubobjectReferences(UObject* Object, int32 MaxDepth)
	{
		if (!IsValid(Object) || Object->IsTemplate() || IsGarbageCollecting())
		{
			return 0;
		}

		Private::FRelinkStats Stats;
		Private::RelinkObject(Object, 0, MaxDepth, Stats);

		if (Stats.NumUnresolved > 0 && ReportOnce(Object, TEXT("UnresolvedDefaultSubobjects")))
		{
			UE_LOGF(LogDisplayClusterGame, Warning, "RelinkNullDefaultSubobjectReferences: %ls has %d unresolved default subobject reference(s). "
				"The components were not restored, usually because Multi-User brought the actor back after a local delete without them. "
				"Enable verbose logging of LogDisplayClusterGame for details.", *Object->GetPathName(), Stats.NumUnresolved);
		}

		if (Stats.NumStale > 0 && ReportOnce(Object, TEXT("StaleDefaultSubobjects")))
		{
			UE_LOGF(LogDisplayClusterGame, Warning, "RelinkNullDefaultSubobjectReferences: %ls has %d stale default subobject reference(s) to garbage objects. "
				"They are cleared by the next garbage collection. Enable verbose logging of LogDisplayClusterGame for details.",
				*Object->GetPathName(), Stats.NumStale);
		}

		return Stats.NumRelinked;
	}
}

#endif // WITH_EDITOR
