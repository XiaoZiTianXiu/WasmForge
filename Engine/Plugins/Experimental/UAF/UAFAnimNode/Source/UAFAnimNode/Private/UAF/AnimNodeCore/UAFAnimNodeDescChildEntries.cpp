// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAnimNodeDescChildEntries.h"

#if WITH_EDITORONLY_DATA

#include "Algo/Reverse.h"
#include "Async/SharedLock.h"
#include "Async/SharedMutex.h"
#include "Async/UniqueLock.h"
#include "Containers/Map.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/UniquePtr.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::UAF
{
	namespace Private
	{
		// The key UHT emits on a TInstancedStruct property, holding the element type's path name.
		static const FName NAME_BaseStruct("BaseStruct");

		/**
		 * The declared base when StructProperty holds a TInstancedStruct of an anim node descriptor, or nullptr, with
		 * MetadataOwner supplying the BaseStruct key. For an array of instanced structs UHT puts that key on the array
		 * property rather than on its inner, hence the split.
		 *
		 * Resolving the path instead of string-comparing it - as GetBaseNodeAllowedStructs in UAFAnimNodeDescExDetails
		 * does - keeps an entry declared as TInstancedStruct<FUAFModifierAnimNodeDesc>, or any future narrower base,
		 * recognizable as a child.
		 */
		static const UScriptStruct* FindInstancedDescBaseStruct(const FProperty& MetadataOwner, const FStructProperty* StructProperty)
		{
			if (StructProperty == nullptr || StructProperty->Struct != FInstancedStruct::StaticStruct())
			{
				return nullptr;
			}

			const FString* BasePath = MetadataOwner.FindMetaData(NAME_BaseStruct);
			if (BasePath == nullptr)
			{
				return nullptr;
			}

			const UScriptStruct* BaseStruct = UClass::TryFindTypeSlow<UScriptStruct>(*BasePath);
			if (BaseStruct == nullptr || !BaseStruct->IsChildOf(FUAFAnimNodeDesc::StaticStruct()))
			{
				return nullptr;
			}

			return BaseStruct;
		}

		struct FStructChildEntries
		{
			TArray<FUAFChildNodeEntry> Entries;
			TArray<FUAFChildNodeEntry> DeprecatedEntries;
			TArray<const FProperty*> UnsupportedArrays;
		};

		/**
		 * Memoizes the per-descriptor entry lists. The entries hold FProperty pointers, which Live Coding invalidates
		 * when it reinstances a struct, so the whole cache is dropped on reload.
		 *
		 * Locked, because a descriptor deserializes on the async loading thread and converts old content there.
		 * Each entry list is heap allocated and never moves, so a view into one outlives the lock that produced it.
		 *
		 * A reload retires the lists rather than freeing them: the async loading thread can be walking one while
		 * the game thread handles the reload. The FProperty pointers in a retired list stay valid for that walk,
		 * because the old struct owns them until a garbage collection, and a collection cannot run while the async
		 * loading thread holds its FGCScopeGuard.
		 *
		 * The next collection frees the retired lists. A reload and a collection both run on the game thread, and
		 * the collection's reachability pass waits for any walk that was running during the reload. A walk that
		 * starts after the reload finds the new lists, so nothing reads a retired list once a collection completes.
		 */
		class FChildEntryCache
		{
		public:
			FChildEntryCache()
			{
				FCoreUObjectDelegates::ReloadCompleteDelegate.AddRaw(this, &FChildEntryCache::HandleReloadComplete);
				FCoreUObjectDelegates::GetPostGarbageCollect().AddRaw(this, &FChildEntryCache::HandlePostGarbageCollect);
			}

			~FChildEntryCache()
			{
				FCoreUObjectDelegates::ReloadCompleteDelegate.RemoveAll(this);
				FCoreUObjectDelegates::GetPostGarbageCollect().RemoveAll(this);
			}

			const FStructChildEntries& Get(const UScriptStruct* DescStruct)
			{
				{
					UE::TSharedLock SharedLock(Mutex);
					if (const TUniquePtr<FStructChildEntries>* Existing = Entries.Find(DescStruct))
					{
						return **Existing;
					}
				}

				UE::TUniqueLock UniqueLock(Mutex);

				// Another thread can have added this entry between the two locks
				if (const TUniquePtr<FStructChildEntries>* Existing = Entries.Find(DescStruct))
				{
					return **Existing;
				}

				TUniquePtr<FStructChildEntries>& Added = Entries.Add(DescStruct, MakeUnique<FStructChildEntries>());
				GatherChildEntries(DescStruct, *Added);
				return *Added;
			}

			const FStructChildEntries& GetEmpty() const
			{
				return Empty;
			}

		private:
			static void GatherChildEntries(const UScriptStruct* DescStruct, FStructChildEntries& OutEntries)
			{
				// Visit base-most struct first, pins will be in declared order with parent struct pins first
				TArray<const UStruct*, TInlineAllocator<8>> InheritanceChain;
				for (const UStruct* Current = DescStruct; Current != nullptr; Current = Current->GetSuperStruct())
				{
					InheritanceChain.Add(Current);
				}
				Algo::Reverse(InheritanceChain);

				for (const UStruct* Current : InheritanceChain)
				{
					for (const FField* Field = Current->ChildProperties; Field != nullptr; Field = Field->Next)
					{
						const FProperty* Property = CastField<const FProperty>(Field);
						if (Property == nullptr)
						{
							continue;
						}

						// A deprecated member is not a pin, but old content can still hold a child in it
						const bool bIsDeprecated = Property->HasAnyPropertyFlags(CPF_Deprecated);
						TArray<FUAFChildNodeEntry>& EntryList = bIsDeprecated ? OutEntries.DeprecatedEntries : OutEntries.Entries;

						if (const FStructProperty* StructProperty = CastField<const FStructProperty>(Property))
						{
							// Exact compare: nothing derives from FUAFAnimNodeDescEx.
							if (StructProperty->Struct == FUAFAnimNodeDescEx::StaticStruct())
							{
								EntryList.Add({ StructProperty, StructProperty->GetFName(), EUAFChildNodeEntryKind::DescEx });
							}
							else if (const UScriptStruct* BaseStruct = FindInstancedDescBaseStruct(*StructProperty, StructProperty))
							{
								EntryList.Add({ StructProperty, StructProperty->GetFName(), EUAFChildNodeEntryKind::InstancedStruct, BaseStruct });
							}
						}
						else if (bIsDeprecated)
						{
							continue;
						}
						else if (const FArrayProperty* ArrayProperty = CastField<const FArrayProperty>(Property))
						{
							if (FindInstancedDescBaseStruct(*ArrayProperty, CastField<const FStructProperty>(ArrayProperty->Inner)) != nullptr)
							{
								OutEntries.UnsupportedArrays.Add(ArrayProperty);
							}
						}
					}
				}
			}

			void HandleReloadComplete(EReloadCompleteReason Reason)
			{
				UE::TUniqueLock UniqueLock(Mutex);

				Retired.Reserve(Retired.Num() + Entries.Num());
				for (TPair<const UScriptStruct*, TUniquePtr<FStructChildEntries>>& Pair : Entries)
				{
					Retired.Add(MoveTemp(Pair.Value));
				}

				Entries.Reset();
			}

			void HandlePostGarbageCollect()
			{
				UE::TUniqueLock UniqueLock(Mutex);
				Retired.Empty();
			}

			UE::FSharedMutex Mutex;
			TMap<const UScriptStruct*, TUniquePtr<FStructChildEntries>> Entries;

			// Lists dropped by a reload, which a view taken before the reload can still read until the next collection
			TArray<TUniquePtr<FStructChildEntries>> Retired;

			FStructChildEntries Empty;
		};

		static FChildEntryCache& GetChildEntryCache()
		{
			static FChildEntryCache Cache;
			return Cache;
		}

		static const FStructChildEntries& GetEntriesChecked(const UScriptStruct* DescStruct)
		{
			FChildEntryCache& Cache = GetChildEntryCache();
			if (DescStruct == nullptr || !DescStruct->IsChildOf(FUAFAnimNodeDesc::StaticStruct()))
			{
				return Cache.GetEmpty();
			}

			return Cache.Get(DescStruct);
		}
	}

	void InitChildNodeEntries()
	{
		Private::GetChildEntryCache();
	}

	TConstArrayView<FUAFChildNodeEntry> GetChildNodeEntries(const UScriptStruct* DescStruct)
	{
		return Private::GetEntriesChecked(DescStruct).Entries;
	}

	TConstArrayView<FUAFChildNodeEntry> GetDeprecatedChildNodeEntries(const UScriptStruct* DescStruct)
	{
		return Private::GetEntriesChecked(DescStruct).DeprecatedEntries;
	}

	bool IsChildNodeEntryProperty(const FProperty* Property)
	{
		const FStructProperty* StructProperty = CastField<const FStructProperty>(Property);
		if (StructProperty == nullptr)
		{
			return false;
		}

		return StructProperty->Struct == FUAFAnimNodeDescEx::StaticStruct()
			|| Private::FindInstancedDescBaseStruct(*StructProperty, StructProperty) != nullptr;
	}

	TConstArrayView<const FProperty*> GetUnsupportedChildArrays(const UScriptStruct* DescStruct)
	{
		return Private::GetEntriesChecked(DescStruct).UnsupportedArrays;
	}
}

#endif // WITH_EDITORONLY_DATA
