// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/ContainersFwd.h"

#include "UObject/NameTypes.h"
#include "UObject/Class.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "Animation/AnimTypes.h"
#include "Animation/WrappedAttribute.h"
#include "BoneContainer.h"
#include "Traits/ElementType.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "AttributeId.h"
#include "AttributeReference.h"

#include "BoneIndices.h"

enum class ECustomAttributeBlendType : uint8;

namespace UE
{
	namespace Anim
	{
		namespace Conversion
		{
			template<typename BoneIndexTypeA, typename BoneIndexTypeB>
			BoneIndexTypeB MakeIndex(BoneIndexTypeA BoneIndex, const FBoneContainer& BoneContainer)
			{
				return BoneIndexTypeB();
			}

			template<>
			inline FMeshPoseBoneIndex MakeIndex(FCompactPoseBoneIndex BoneIndex, const FBoneContainer& BoneContainer)
			{
				// Guard against invalid compact-pose indexing
				const bool bValidBoneIndex = BoneContainer.GetBoneIndicesArray().IsValidIndex(BoneIndex.GetInt());
				return bValidBoneIndex ? BoneContainer.MakeMeshPoseIndex(BoneIndex) : FMeshPoseBoneIndex(INDEX_NONE);
			}
			
			template<>
			inline FCompactPoseBoneIndex MakeIndex(FMeshPoseBoneIndex BoneIndex, const FBoneContainer& BoneContainer)
			{
				return BoneContainer.MakeCompactPoseIndex(BoneIndex);
			}
		}

		/** Runtime container for Animation Attributes, providing a TMap like interface. Used in FStack*/
		template<typename BoneIndexType, typename AllocatorType = FDefaultAllocator>
		struct TAttributeContainer
		{
			/** Bookkeeping allocator: stack containers use FAnimStackAllocator, heap containers use TInlineAllocator<8> */
			using BookkeepingAllocator = std::conditional_t<std::is_same_v<AllocatorType, FAnimStackAllocator>,	FAnimStackAllocator, TInlineAllocator<8>>;

		public:		
			TAttributeContainer() = default;
							
			TAttributeContainer(const TAttributeContainer& Other)
			{
				CopyFrom(Other);
			}
			
			TAttributeContainer& operator=(const TAttributeContainer& Other) 
			{
				CopyFrom(Other);
				return *this;
			}
			
			TAttributeContainer(TAttributeContainer&& Other)
			{
				MoveFrom(Other);
			}
			
			TAttributeContainer& operator=(TAttributeContainer&& Other)
			{
				MoveFrom(Other);
				return *this;
			}
			
			/** Copies all contained data from another Container instance using another memory allocator */
			template <typename OtherAllocator>
			void CopyFrom(const TAttributeContainer<BoneIndexType, OtherAllocator>& Other)
			{
				UniqueTypes = Other.UniqueTypes;
				const int32 NumTypes = Other.TypeEntries.Num();
				TypeEntries.Reset(NumTypes);
				TypeEntries.SetNum(NumTypes);
				for (int32 TypeIndex = 0; TypeIndex < NumTypes; ++TypeIndex)
				{
					TypeEntries[TypeIndex].CopyFrom(Other.TypeEntries[TypeIndex]);
				}
			}
			template<class OtherBoneIndexType, typename OtherAllocator>
			void CopyFrom(const TAttributeContainer<OtherBoneIndexType, OtherAllocator>& Other, const TMap<OtherBoneIndexType, BoneIndexType>& IndexMapping)
			{
				UniqueTypes = Other.UniqueTypes;
				const int32 NumTypes = Other.TypeEntries.Num();
				TypeEntries.Reset(NumTypes);
				TypeEntries.SetNum(NumTypes);
				
				for (int32 TypeIndex = 0; TypeIndex < NumTypes; ++TypeIndex)
				{					
					TypeEntries[TypeIndex].CopyFrom(Other.TypeEntries[TypeIndex], IndexMapping);
				}
			}

			template<class OtherBoneIndexType, typename OtherAllocator>
			void CopyFrom(const TAttributeContainer<OtherBoneIndexType, OtherAllocator>& Other, const FBoneContainer& BoneContainer)
			{
				UniqueTypes = Other.UniqueTypes;
				const int32 NumTypes = Other.TypeEntries.Num();
				TypeEntries.Reset(NumTypes);
				TypeEntries.SetNum(NumTypes);
				for (int32 TypeIndex = 0; TypeIndex < NumTypes; ++TypeIndex)
				{
					// Build bone index mapping on demand from the other container's identifiers
					TMap<OtherBoneIndexType, BoneIndexType> IndexMapping;
					for (const FAttributeId& OtherId : Other.TypeEntries[TypeIndex].GetIdentifiers())
					{
						OtherBoneIndexType OtherIndex(OtherId.GetIndex());
						if (!IndexMapping.Contains(OtherIndex))
						{
							BoneIndexType MyIndex = Conversion::MakeIndex<OtherBoneIndexType, BoneIndexType>(OtherIndex, BoneContainer);
							if (MyIndex.IsValid())
							{
								IndexMapping.Add(OtherIndex, MyIndex);
							}
						}
					}
					
					TypeEntries[TypeIndex].CopyFrom(Other.TypeEntries[TypeIndex], IndexMapping);
				}
			}

			/** Copies all contained data from another Container instance using the same memory allocator */
			void CopyFrom(const TAttributeContainer<BoneIndexType, AllocatorType>& Other)
			{
				if (&Other != this)
				{
					UniqueTypes = Other.UniqueTypes;
					const int32 NumTypes = Other.TypeEntries.Num();
					TypeEntries.Reset(NumTypes);
					TypeEntries.SetNum(NumTypes);
					for (int32 TypeIndex = 0; TypeIndex < NumTypes; ++TypeIndex)
					{
						TypeEntries[TypeIndex].CopyFrom(Other.TypeEntries[TypeIndex]);
					}
				}
			}

			/** Moves all contained data from another Container instance, once moved the other Container instance data is invalid */
			void MoveFrom(TAttributeContainer<BoneIndexType, AllocatorType>& Other)
			{
				if (&Other == this)
				{
					return;
				}

				UniqueTypes = MoveTemp(Other.UniqueTypes);
				const int32 NumTypes = Other.TypeEntries.Num();
				TypeEntries.SetNum(NumTypes);
				for (int32 TypeIndex = 0; TypeIndex < NumTypes; ++TypeIndex)
				{
					TypeEntries[TypeIndex].MoveFrom(Other.TypeEntries[TypeIndex]);
				}
				// Leave the source genuinely empty: reset entries with no unique types would fail the size ensure on its next add
				Other.TypeEntries.Empty();
			}

			/** Returns whether or not any this container contains any entries */
			bool ContainsData() const
			{
				return TypeEntries.Num() != 0;
			}

			/** Cleans out all contained entries and types */
			void Empty()
			{
				TypeEntries.Empty();
				UniqueTypes.Empty();
			}

			bool operator==(const TAttributeContainer<BoneIndexType, AllocatorType>& Other) const
			{
				return !(*this != Other);
			}

			bool operator!=(const TAttributeContainer<BoneIndexType, AllocatorType>& Other) const
			{
				if (TypeEntries.Num() != Other.TypeEntries.Num())
				{
					return true;
				}

				for (int32 ThisTypeIndex = 0; ThisTypeIndex < TypeEntries.Num(); ++ThisTypeIndex)
				{
					const FAttributeTypeEntry& Entry = TypeEntries[ThisTypeIndex];
					const UScriptStruct* ThisType = Entry.WeakTypeScriptStruct.Get();

					// The same type can sit at a different index in the other container, so look it up rather than reuse this index
					const int32 OtherTypeIndex = Other.FindTypeIndex(ThisType);
					if (OtherTypeIndex == INDEX_NONE)
					{
						return true;
					}
					const FAttributeTypeEntry& OtherEntry = Other.TypeEntries[OtherTypeIndex];

					TConstArrayView<FAttributeReference> Values = Entry.GetValues();
					TConstArrayView<FAttributeReference> OtherValues = OtherEntry.GetValues();
					if (Values.Num() != OtherValues.Num())
					{
						return true;
					}

					TConstArrayView<FAttributeId> AttributeIdentifiers = Entry.GetIdentifiers();
					for (int32 ThisAttributeIndex = 0; ThisAttributeIndex < Values.Num(); ++ThisAttributeIndex)
					{
						const int32 OtherAttributeIndex = OtherEntry.IndexOfIdentifier(AttributeIdentifiers[ThisAttributeIndex]);
						if (OtherAttributeIndex == INDEX_NONE || !ThisType->CompareScriptStruct(Values[ThisAttributeIndex].GetPtr<void>(), OtherValues[OtherAttributeIndex].GetPtr<void>(), 0))
						{
							return true;
						}
					}
				}

				return false;
			}
			
			/**
			* Adds a new attribute type/value entry of the specified underlying AttributeType.
			*
			* @param	InAttributeId		Key to be used for the entry
			* @param	Attribute			Value for the new entry
			*
			* @return	The ptr to the added and populated entry, to be used for populating the data, nullptr if adding it failed
			*/
			template<typename AttributeType>
			AttributeType* Add(const FAttributeId& InAttributeId, const AttributeType& Attribute)
			{
				const int32 TypeIndex = FindOrAddTypeIndex(AttributeType::StaticStruct());
				FAttributeTypeEntry& TypeEntry = TypeEntries[TypeIndex];

				const int32 ExistingAttributeIndex = TypeEntry.IndexOfIdentifier(InAttributeId);

				// Should only add an attribute once
				if (ensure(ExistingAttributeIndex == INDEX_NONE))
				{
					uint8* EntryMemory = TypeEntry.Add(InAttributeId);
					TypeEntry.CopyIntoEntry(EntryMemory, &Attribute);
					return (AttributeType*)EntryMemory;
				}

				return nullptr;
			}

			/**
			* Adds a new attribute type/value entry for the specified InScriptType.
			*
			* @param	InScriptStruct		UScriptStruct (type) for the entry
			* @param	InAttributeId		Key to be used for the entry
			*
			* @return	The ptr to the added entry, to be used for populating the data, nullptr if adding it failed
			*/
			uint8* Add(const UScriptStruct* InScriptStruct, const FAttributeId& InAttributeId)
			{
				const int32 TypeIndex = FindOrAddTypeIndex(const_cast<UScriptStruct*>(InScriptStruct));
				FAttributeTypeEntry& TypeEntry = TypeEntries[TypeIndex];

				const int32 ExistingAttributeIndex = TypeEntry.IndexOfIdentifier(InAttributeId);

				// Should only add an attribute once
				if (ensure(ExistingAttributeIndex == INDEX_NONE))
				{
					uint8* EntryMemory = TypeEntry.Add(InAttributeId);
					TypeEntry.InitializeEntry(EntryMemory);
					return EntryMemory;
				}

				return nullptr;
			}

			/**
			* Adds a new attribute type/value entry of the specified AttributeType, without checking whether it already exists.
			* Only safe when the caller guarantees the identifier is not yet present in the container.
			*
			* @param	InAttributeId		Key to be used for the entry
			*
			* @return	The ptr to the added entry, to be used for populating the data
			*/
			template<typename AttributeType>
			AttributeType* AddUnchecked(const FAttributeId& InAttributeId)
			{
				const int32 TypeIndex = FindOrAddTypeIndex(AttributeType::StaticStruct());
				FAttributeTypeEntry& TypeEntry = TypeEntries[TypeIndex];
				checkSlow(TypeEntry.IndexOfIdentifier(InAttributeId) == INDEX_NONE);

				uint8* EntryMemory = TypeEntry.Add(InAttributeId);
				TypeEntry.InitializeEntry(EntryMemory);
				return (AttributeType*)EntryMemory;
			}

			template<typename AttributeType>
			AttributeType* AddUnchecked(const FAttributeId& InAttributeId, const AttributeType& Attribute)
			{
				const int32 TypeIndex = FindOrAddTypeIndex(AttributeType::StaticStruct());
				FAttributeTypeEntry& TypeEntry = TypeEntries[TypeIndex];
				checkSlow(TypeEntry.IndexOfIdentifier(InAttributeId) == INDEX_NONE);

				uint8* EntryMemory = TypeEntry.Add(InAttributeId);
				TypeEntry.CopyIntoEntry(EntryMemory, &Attribute);
				return (AttributeType*)EntryMemory;
			}

			uint8* AddUnchecked(const UScriptStruct* InScriptStruct, const FAttributeId& InAttributeId)
			{
				const int32 TypeIndex = FindOrAddTypeIndex(const_cast<UScriptStruct*>(InScriptStruct));
				FAttributeTypeEntry& TypeEntry = TypeEntries[TypeIndex];
				checkSlow(TypeEntry.IndexOfIdentifier(InAttributeId) == INDEX_NONE);

				uint8* EntryMemory = TypeEntry.Add(InAttributeId);
				TypeEntry.InitializeEntry(EntryMemory);
				return EntryMemory;
			}

			uint8* AddUnchecked(const UScriptStruct* InScriptStruct, const FAttributeId& InAttributeId, const void* InSourceValue)
			{
				const int32 TypeIndex = FindOrAddTypeIndex(const_cast<UScriptStruct*>(InScriptStruct));
				FAttributeTypeEntry& TypeEntry = TypeEntries[TypeIndex];
				checkSlow(TypeEntry.IndexOfIdentifier(InAttributeId) == INDEX_NONE);

				uint8* EntryMemory = TypeEntry.Add(InAttributeId);
				TypeEntry.CopyIntoEntry(EntryMemory, InSourceValue);
				return EntryMemory;
			}

			/**
			* Adds, if not yet existing, a new attribute type/value entry of the specified AttributeType.
			*
			* @param	InAttributeId		Key to be used for the entry
			*
			* @return	The ptr to the added/existing entry, to be used for populating the data, nullptr if adding it failed
			*/
			template<typename AttributeType>
			AttributeType* FindOrAdd(const FAttributeId& InAttributeId)
			{
				return (AttributeType*)FindOrAdd(AttributeType::StaticStruct(), InAttributeId);
			}

			template<typename AttributeType>
			AttributeType* FindOrAdd(const FAttributeId& InAttributeId, bool& bOutAdded)
			{
				return (AttributeType*)FindOrAdd(AttributeType::StaticStruct(), InAttributeId, bOutAdded);
			}

			/** FindOrAdd reporting whether the entry was newly added, so callers do not need a separate existence lookup */
			uint8* FindOrAdd(const UScriptStruct* InScriptStruct, const FAttributeId& InAttributeId, bool& bOutAdded)
			{
				const int32 TypeIndex = FindOrAddTypeIndex(const_cast<UScriptStruct*>(InScriptStruct));
				FAttributeTypeEntry& TypeEntry = TypeEntries[TypeIndex];

				const int32 ExistingAttributeIndex = TypeEntry.IndexOfIdentifier(InAttributeId);
				bOutAdded = ExistingAttributeIndex == INDEX_NONE;
				if (bOutAdded)
				{
					uint8* EntryMemory = TypeEntry.Add(InAttributeId);
					TypeEntry.InitializeEntry(EntryMemory);
					return EntryMemory;
				}

				return TypeEntry.GetValues()[ExistingAttributeIndex].template GetPtr<uint8>();
			}

			/**
			* Adds, if not yet existing, a new attribute type/value entry for the specified InScriptType.
			*
			* @param	InScriptStruct		UScriptStruct (type) for the entry
			* @param	InAttributeId		Key to be used for the entry
			*
			* @return	The ptr to the added/existing entry, to be used for populating the data, nullptr if adding it failed
			*/
			uint8* FindOrAdd(const UScriptStruct* InScriptStruct, const FAttributeId& InAttributeId)
			{
				const int32 TypeIndex = FindOrAddTypeIndex(const_cast<UScriptStruct*>(InScriptStruct));
				FAttributeTypeEntry& TypeEntry = TypeEntries[TypeIndex];

				const int32 ExistingAttributeIndex = TypeEntry.IndexOfIdentifier(InAttributeId);

				// Should only add an attribute once
				if (ExistingAttributeIndex == INDEX_NONE)
				{
					uint8* EntryMemory = TypeEntry.Add(InAttributeId);
					TypeEntry.InitializeEntry(EntryMemory);
					return EntryMemory;
				}

				return TypeEntry.GetValues()[ExistingAttributeIndex].template GetPtr<uint8>();
			}
			
			/**
			* Tries to find a attribute type/value entry of the specified AttributeType.
			*
			* @param	InAttributeId		Key to be used for seraching the entry
			*
			* @return	The ptr to the entry, to be used for modifying the data, nullptr if it was not found
			*/
			template<typename AttributeType>
			AttributeType* Find(const FAttributeId& InAttributeId)
			{
				return (AttributeType*)Find(AttributeType::StaticStruct(), InAttributeId);
			}

			/**
			* Tries to find a attribute type/value entry for the specified InScriptType.
			*
			* @param	InScriptStruct		UScriptStruct (type) for the entry
			* @param	InAttributeId		Key to be used for seraching the entry
			*
			* @return	The ptr to the entry, to be used for modifying the data, nullptr if it was not found
			*/
			uint8* Find(const UScriptStruct* InScriptStruct, const FAttributeId& InAttributeId)
			{
				const int32 TypeIndex = FindTypeIndex(InScriptStruct);
				if (TypeIndex != INDEX_NONE)
				{
					FAttributeTypeEntry& TypeEntry = TypeEntries[TypeIndex];

					const int32 ExistingAttributeIndex = TypeEntry.IndexOfIdentifier(InAttributeId);

					if (ExistingAttributeIndex != INDEX_NONE)
					{
						return TypeEntry.GetValues()[ExistingAttributeIndex].template GetPtr<uint8>();
					}
				}

				return nullptr;
			}

			/**
			* Tries to find a attribute type/value entry of the specified AttributeType.
			*
			* @param	InAttributeId		Key to be used for seraching the entry
			*
			* @return	The ptr to the constant entry, nullptr if it was not found
			*/
			template<typename AttributeType>
			const AttributeType* Find(const FAttributeId& InAttributeId) const
			{
				return (AttributeType*)Find(AttributeType::StaticStruct(), InAttributeId);
			}

			/**
			* Tries to find a attribute type/value entry for the specified InScriptType.
			*
			* @param	InScriptStruct		UScriptStruct (type) for the entry
			* @param	InAttributeId		Key to be used for seraching the entry
			*
			* @return	The ptr to the constant entry, nullptr if it was not found
			*/
			const uint8* Find(const UScriptStruct* InScriptStruct, const FAttributeId& InAttributeId) const
			{
				const int32 TypeIndex = FindTypeIndex(InScriptStruct);
				if (TypeIndex != INDEX_NONE)
				{
					const FAttributeTypeEntry& TypeEntry = TypeEntries[TypeIndex];

					const int32 ExistingAttributeIndex = TypeEntry.IndexOfIdentifier(InAttributeId);

					if (ExistingAttributeIndex != INDEX_NONE)
					{
						return TypeEntry.GetValues()[ExistingAttributeIndex].template GetPtr<uint8>();
					}
				}

				return nullptr;
			}

			/**
			* Tries to find a attribute type/value entry of the specified AttributeType.
			* Asserts when the attribute was not found.
			*
			* @param	InAttributeId		Key to be used for seraching the entry
			*
			* @return	Reference to the entry
			*/
			template<typename AttributeType>
			AttributeType& FindChecked(const FAttributeId& InAttributeId)
			{
				AttributeType* AttributePtr = nullptr;
				const int32 TypeIndex = FindTypeIndex(AttributeType::StaticStruct());
				if (TypeIndex != INDEX_NONE)
				{
					FAttributeTypeEntry& TypeEntry = TypeEntries[TypeIndex];
					const int32 ExistingAttributeIndex = TypeEntry.IndexOfIdentifier(InAttributeId);
					if (ExistingAttributeIndex != INDEX_NONE)
					{
						AttributePtr = TypeEntry.GetValues()[ExistingAttributeIndex].template GetPtr<AttributeType>();
					}
				}

				checkf(AttributePtr, TEXT("Failed TAttributeContainer::FindChecked"));
				return *AttributePtr;
			}

			/**
			* Tries to find a attribute type/value entry of the specified AttributeType.
			* Asserts when the attribute was not found.
			*
			* @param	InAttributeId		Key to be used for seraching the entry
			*
			* @return	Reference to the entry
			*/
			template<typename AttributeType>
			const AttributeType& FindChecked(const FAttributeId& InAttributeId) const
			{
				const AttributeType* AttributePtr = nullptr;
				const int32 TypeIndex = FindTypeIndex(AttributeType::StaticStruct());
				if (TypeIndex != INDEX_NONE)
				{
					const FAttributeTypeEntry& TypeEntry = TypeEntries[TypeIndex];
					const int32 ExistingAttributeIndex = TypeEntry.IndexOfIdentifier(InAttributeId);
					if (ExistingAttributeIndex != INDEX_NONE)
					{
						AttributePtr = TypeEntry.GetValues()[ExistingAttributeIndex].template GetPtr<AttributeType>();
					}
				}

				checkf(AttributePtr, TEXT("Failed TAttributeContainer::FindChecked"));
				return *AttributePtr;
			}

			/**
			* Tries to find and return the indedx of a attribute type/value entry of the specified AttributeType.
			*
			* @param	InAttributeId		Key to be used for seraching the entry
			*
			* @return	Index to the entry, INDEX_NONE if not found
			*/
			template<typename AttributeType>
			int32 IndexOfByKey(const FAttributeId& InAttributeId) const
			{
				return IndexOfByKey(AttributeType::StaticStruct(), InAttributeId);
			}

			/**
			* Tries to find and return the index of a attribute type/value entry of the specified AttributeType.
			*
			* @param	InScriptStruct		Attribute ScriptStruct to search for 
			* @param	InAttributeId		Key to be used for searching the entry
			*
			* @return	Index to the entry, INDEX_NONE if not found
			*/
			int32 IndexOfByKey(const UScriptStruct* InScriptStruct, const FAttributeId& InAttributeId) const
			{
				const int32 TypeIndex = FindTypeIndex(InScriptStruct);
				if (TypeIndex != INDEX_NONE)
				{
					const int32 ExistingAttributeIndex = TypeEntries[TypeIndex].IndexOfIdentifier(InAttributeId);
					return ExistingAttributeIndex;
				}

				return INDEX_NONE;
			}
			
			/**
			* Removes, if existing, an attribute type/value entry of the specified AttributeType.
			*
			* @param	InAttributeId		Key of the entry to be removed
			*
			* @return	Whether or not the removal was succesful
			*/
			template<typename AttributeType>
			bool Remove(const FAttributeId& InAttributeId)
			{
				return Remove(AttributeType::StaticStruct(), InAttributeId);
			}
			
			/**
			* Removes, if existing, an attribute type/value entry for the specified InScriptType.
			*
			* @param	InAttributeId		Key of the entry to be removed
			*
			* @return	Whether or not the removal was succesful
			*/
			bool Remove(const UScriptStruct* InScriptStruct, const FAttributeId& InAttributeId)
			{
				const int32 TypeIndex = FindTypeIndex(InScriptStruct);
				if (TypeIndex != INDEX_NONE)
				{
					const int32 AttributeIndex = TypeEntries[TypeIndex].IndexOfIdentifier(InAttributeId);

					// Can only remove if it exists
					if (AttributeIndex != INDEX_NONE)
					{
						TConstArrayView<FAttributeReference> TypedArray = TypeEntries[TypeIndex].GetValues();
						// If removing the last one, remove all data for the attribute type
						if (TypedArray.Num() == 1)
						{
							// UniqueTypes is index-parallel to TypeEntries (consumers pair them by index), so both are swap-removed at the same index
							UniqueTypes.RemoveAtSwap(TypeIndex);
							TypeEntries[TypeIndex].Reset();
							TypeEntries.RemoveAtSwap(TypeIndex);
						}
						else
						{
							TypeEntries[TypeIndex].Remove(AttributeIndex);
						}

						return true;
					}
				}
				

				return false;
			}

			/**
			* Removes all, if existing, an attribute type/value entries of the specified AttributeType.
			*
			* @return	Whether or not the removal was successful
			*/
			template<typename AttributeType>
			bool RemoveAll()
			{
				return RemoveAll(AttributeType::StaticStruct());
			}

			/**
			* Removes all, if existing, an attribute type/value entries for the specified InScriptType.
			*
			* @return	Whether or not the removal was succesful
			*/
			bool RemoveAll(const UScriptStruct* InScriptStruct)
			{
				const int32 TypeIndex = FindTypeIndex(InScriptStruct);
				if (TypeIndex != INDEX_NONE)
				{
					// UniqueTypes is index-parallel to TypeEntries (consumers pair them by index), so both are swap-removed at the same index
					UniqueTypes.RemoveAtSwap(TypeIndex);
					TypeEntries[TypeIndex].Reset();
					TypeEntries.RemoveAtSwap(TypeIndex);

					return true;
				}

				return false;
			}

			UE_DEPRECATED(6.0, "RemoveAll has been deprecated, please use other signature")			
			bool RemoveAll(const UScriptStruct* InScriptStruct, const FAttributeId& InAttributeId) { return RemoveAll(InScriptStruct); }

			/*
			* @return The TypeIndex for the specified InScriptStruct type, INDEX_NONE if not found
			*/
			int32 FindTypeIndex(const UScriptStruct* InScriptStruct) const
			{
				// Hash first as the cheap reject; the struct compare on a hit keeps two structs whose pointer hashes collide from aliasing
				return TypeEntries.IndexOfByPredicate([InScriptStruct, Hash = GetTypeHash(InScriptStruct)](const FAttributeTypeEntry& Entry)
				{
					return Entry.TypeHash == Hash && Entry.WeakTypeScriptStruct == InScriptStruct;
				});
			}
			 
			/*
			* @return ArrayView of all the contained keys for the provided TypeIndex
			*/
			TConstArrayView<FAttributeId> GetIdentifiers(int32 TypeIndex) const
			{
				return TypeEntries[TypeIndex].GetIdentifiers();
			}

			UE_DEPRECATED(6.0, "GetKeys has been deprecated please use GetIdentifiers instead")
			TConstArrayView<FAttributeId> GetKeys(int32 TypeIndex) const
			{
				return GetIdentifiers(TypeIndex);
			}

			/*
			* @return ArrayView of the precomputed identifier hashes for the provided TypeIndex, parallel to GetIdentifiers; a matching hash is only a candidate, the identifier decides
			*/
			TConstArrayView<uint32> GetIdentifierHashes(int32 TypeIndex) const
			{
				return TypeEntries[TypeIndex].GetIdentifierHashes();
			}

			/*
			* @return ArrayView of all the contained values for the provided TypeIndex
			*/
			TConstArrayView<FAttributeReference> GetValuesView(int32 TypeIndex) const
			{
				return TypeEntries[TypeIndex].GetValues();
			}

			TArrayView<FAttributeReference> GetValuesView(int32 TypeIndex)
			{
				return TypeEntries[TypeIndex].GetValues();
			}

			UE_DEPRECATED(6.0, "GetValues has been deprecated please use GetValuesView instead")
			TConstArrayView<FAttributeReference> GetValues(int32 TypeIndex) const
			{
				return GetValuesView(TypeIndex);
			}

			/*
			* @return Array of all the contained attribute types (UScriptStruct)
			*/
			const TArray<TWeakObjectPtr<UScriptStruct>>& GetUniqueTypes() const { return UniqueTypes; }

			/*
			* @return ArrayView of all the contained attribute types (UScriptStruct)
			*/
			TConstArrayView<TWeakObjectPtr<UScriptStruct>> GetUniqueTypesView() const { return UniqueTypes; }

			/*
			* @return Whether or not the container holds any attribute types
			*/
			bool ContainsTypes() const { return UniqueTypes.Num() > 0; }

			/*
			* Populate out parameter OutAttributeKeyNames for all contained attribute identifiers
			* 
			* @return bool, whether or not any attribute key names were present 
			*/
			template<typename ArrayAllocator>
			bool GetAllIdentifierNames(TArray<FName, ArrayAllocator>& OutAttributeIdentifierNames) const
			{
				if (!TypeEntries.IsEmpty())
				{
					for(const FAttributeTypeEntry& TypeEntry : TypeEntries)
					{
						for (const FAttributeId& AttributeId : TypeEntry.GetIdentifiers())
						{
							OutAttributeIdentifierNames.AddUnique(AttributeId.GetName());
						}
					}
				
					return true;
				}

				return false;
			}

			template<typename ArrayAllocator>
			UE_DEPRECATED(6.0, "GetAllKeyNames has been deprecated please use GetAllIdentifierNames instead")
			bool GetAllKeyNames(TArray<FName, ArrayAllocator>& OutAttributeIdentifierNames) const
			{
				return GetAllIdentifierNames<ArrayAllocator>(OutAttributeIdentifierNames);
			}

		UE_DEPRECATED(6.0, "Use BuildUniqueBoneIndices instead")
		TArray<int32> GetUniqueTypedBoneIndices(int32 TypeIndex) const
		{
			TArray<int32> BoneIndices;
			BuildUniqueBoneIndices(TypeIndex, BoneIndices);
			return BoneIndices;
		}

		/** Build unique bone indices on demand for a specific attribute type */
		template<typename ArrayAllocator = FDefaultAllocator>
		void BuildUniqueBoneIndices(int32 TypeIndex, TArray<int32, ArrayAllocator>& OutBoneIndices) const
		{
			OutBoneIndices.Reset();
			for (const FAttributeId& Id : TypeEntries[TypeIndex].GetIdentifiers())
			{
				OutBoneIndices.AddUnique(Id.GetIndex());
			}
		}

		/** Returns the number of attribute entries for a specific type */
		int32 GetNumEntriesForType(int32 TypeIndex) const
		{
			return TypeEntries[TypeIndex].GetIdentifiers().Num();
		}

			/*
			* @return total number of attributes
			*/
			int32 Num() const
			{
				int32 NumAttributes = 0;
				for(const FAttributeTypeEntry& TypeEntry : TypeEntries)
				{
					NumAttributes += TypeEntry.GetIdentifiers().Num();
				}

				return NumAttributes;
			}

			/*
			* @return Whether the container holds no entries of the provided type; the blend operators require this of their output type before their unchecked adds
			*/
			bool IsTypeEmpty(const UScriptStruct* InScriptStruct) const
			{
				const int32 TypeIndex = FindTypeIndex(InScriptStruct);
				return TypeIndex == INDEX_NONE || TypeEntries[TypeIndex].GetIdentifiers().Num() == 0;
			}

		protected:
			/*
			* @return Array of all the contained values for the provided TypeIndex
			*/
			TArray<FAttributeReference, BookkeepingAllocator>& GetValuesInternal(int32 TypeIndex)
			{
				return TypeEntries[TypeIndex].GetValuesArray();
			}

			/*
			* @return Array of all the contained keys for the provided TypeIndex
			*/
			TArray<FAttributeId, BookkeepingAllocator>& GetKeysInternal(int32 TypeIndex)
			{
				return TypeEntries[TypeIndex].GetIdentifiersArray();
			}

			/** Find or add a new root-level entry for the provided attribute data type, returning the index into the arrays representing the type */
			int32 FindOrAddTypeIndex(UScriptStruct* InScriptStruct)
			{
				int32 TypeIndex = FindTypeIndex(InScriptStruct);

				if (TypeIndex == INDEX_NONE)
				{
					UniqueTypes.AddUnique(InScriptStruct);
					TypeIndex = TypeEntries.AddDefaulted();
					TypeEntries[TypeIndex].Init(InScriptStruct);
					ensure(TypeEntries.Num() == UniqueTypes.Num());
				}

				check(TypeIndex != INDEX_NONE);
				return TypeIndex;
			}
				
			const TArray<FAttributeId, BookkeepingAllocator>& GetIdentifiersArray(int32 TypeIndex) const
			{
				return TypeEntries[TypeIndex].GetIdentifiersArray();
			}			
		protected:
			struct FAttributeTypeEntry
			{
				typedef uint8* FAttributeBlock;
				typedef uint8* FAttributeEntry;
				
				TArrayView<FAttributeReference> GetValues() { return Values; }
				TConstArrayView<FAttributeReference> GetValues() const { return Values; }
				TConstArrayView<FAttributeId> GetIdentifiers() const { return Identifiers; }

				TConstArrayView<uint32> GetIdentifierHashes() const { return IdentifierHashes; }

				TArray<FAttributeReference, BookkeepingAllocator>& GetValuesArray() { return Values; }
				const TArray<FAttributeReference, BookkeepingAllocator>& GetValuesArray() const { return Values; }
				
				TArray<FAttributeId, BookkeepingAllocator>& GetIdentifiersArray() { return Identifiers; }
				const TArray<FAttributeId, BookkeepingAllocator>& GetIdentifiersArray() const { return Identifiers; }

				TWeakObjectPtr<const UScriptStruct> GetScriptStruct() const { return WeakTypeScriptStruct; }

				/** Index of the entry for InAttributeId; the hash scan is the fast path, the identifier compare on a hit keeps colliding identifiers apart */
				int32 IndexOfIdentifier(const FAttributeId& InAttributeId) const
				{
					const uint32 Hash = GetTypeHash(InAttributeId);
					const int32 NumEntries = IdentifierHashes.Num();
					for (int32 Index = 0; Index < NumEntries; ++Index)
					{
						if (IdentifierHashes[Index] == Hash && Identifiers[Index] == InAttributeId)
						{
							return Index;
						}
					}
					return INDEX_NONE;
				}

				template<typename AttributeTypeEntry>
				void CopyFrom(const AttributeTypeEntry& Other)
				{
					Reset();
					
					Identifiers = Other.GetIdentifiers();
					IdentifierHashes = Other.GetIdentifierHashes();
					Init(Other.GetScriptStruct().Get());
					
					TConstArrayView<FAttributeReference> OtherValues = Other.GetValues();

					Values.SetNum(OtherValues.Num());
					PreAllocate(OtherValues.Num());
					
					for (int32 Index = 0; Index < OtherValues.Num(); ++Index)
					{
						const FAttributeReference& OtherValue = OtherValues[Index];
						uint8* EntryMemoryPtr = AllocateEntry();
						CopyIntoEntry(EntryMemoryPtr, OtherValue.GetPtr<void>());
						Values[Index] = FAttributeReference(EntryMemoryPtr);
					}
				}

				template<typename AttributeTypeEntry, typename OtherBoneIndexType>
				void CopyFrom(const AttributeTypeEntry& Other, const TMap<OtherBoneIndexType, BoneIndexType>& InBoneIndexMapping)
				{
					Reset();
					
					
					Init(Other.GetScriptStruct().Get());

					TConstArrayView<FAttributeId> OtherIds = Other.GetIdentifiers();
					TConstArrayView<FAttributeReference> OtherValues = Other.GetValues();

					Identifiers.Reserve(OtherValues.Num());
					Values.Reserve(OtherValues.Num());
					IdentifierHashes.Reserve(OtherValues.Num());
					PreAllocate(OtherValues.Num());
					
					for (int32 Index = 0; Index < OtherValues.Num(); ++Index)
					{
						const FAttributeId OtherId = OtherIds[Index];
						if (const BoneIndexType* BoneIndex = InBoneIndexMapping.Find(OtherBoneIndexType(OtherId.GetIndex())))
						{
							const FAttributeId Id(OtherId.GetName(), BoneIndex->GetInt(), OtherId.GetNamespace());
							Identifiers.Add(Id);
							IdentifierHashes.Add(GetTypeHash(Id));
						
							uint8* EntryMemoryPtr = AllocateEntry();
							CopyIntoEntry(EntryMemoryPtr, OtherValues[Index].GetPtr<void>());
							Values.Add(FAttributeReference(EntryMemoryPtr));
						}
					}
				}

				/** Once moved, source is invalid */
				void MoveFrom(FAttributeTypeEntry& Other)
				{
					Reset();
							
					CachedStructSize = Other.CachedStructSize;
					CachedStructAlignment = Other.CachedStructAlignment;
					CachedEntrySize = Other.CachedEntrySize;
					BlockSize = Other.BlockSize;
					NumUsedEntriesInNewestBlock = Other.NumUsedEntriesInNewestBlock;

					AllocatedBlocks = MoveTemp(Other.AllocatedBlocks);
					FreeEntries = MoveTemp(Other.FreeEntries);
					Identifiers = MoveTemp(Other.Identifiers);
					IdentifierHashes = MoveTemp(Other.IdentifierHashes);
					Values = MoveTemp(Other.Values);
					WeakTypeScriptStruct = MoveTemp(Other.WeakTypeScriptStruct);
					TypeHash = Other.TypeHash;
					
					bRequiresDestructor = Other.bRequiresDestructor;
					bIsPOD = Other.bIsPOD;
					bZeroConstructible = Other.bZeroConstructible;

					Other.Reset();
				}

				uint8* Add(const FAttributeId& Identifier)
				{
					uint8* EntryMemoryPtr = AllocateEntry();
					Values.Add(FAttributeReference(EntryMemoryPtr));

					Identifiers.Add(Identifier);
					IdentifierHashes.Add(GetTypeHash(Identifier));

					return EntryMemoryPtr;
				}

				/** Default-initializes a freshly added entry; zero-constructible types (declared or engine-discovered) only need their memory zeroed */
				void InitializeEntry(uint8* EntryMemory) const
				{
					if (bZeroConstructible)
					{
						FMemory::Memzero(EntryMemory, CachedEntrySize);
					}
					else
					{
						WeakTypeScriptStruct->InitializeStruct(EntryMemory);
					}
				}

				/** Populates a freshly added entry from a source value; POD types copy in a single pass, without the default-initialization a copy-assign requires */
				void CopyIntoEntry(uint8* EntryMemory, const void* SourceValue) const
				{
					if (bIsPOD)
					{
						FMemory::Memcpy(EntryMemory, SourceValue, CachedEntrySize);
					}
					else
					{
						// CopyScriptStruct copy-assigns and may read the destination (heap-allocating attribute types release their current allocation), so the entry must be constructed first
						InitializeEntry(EntryMemory);
						WeakTypeScriptStruct->CopyScriptStruct(EntryMemory, SourceValue);
					}
				}

				void Remove(int32 Index)
				{
					Identifiers.RemoveAtSwap(Index);
					IdentifierHashes.RemoveAtSwap(Index);
					FreeEntry(static_cast<FAttributeEntry>(Values[Index].template GetPtr<uint8>()));
					Values.RemoveAtSwap(Index);
				}

				void Reset(bool bFreeMemory = true)
				{
					if (bFreeMemory && BlockSize)
					{
						FreeMemory();
					}

					AllocatedBlocks.Empty();
					FreeEntries.Empty();
					Values.Empty();

					NumUsedEntriesInNewestBlock = 0;
					BlockSize = 0;
					CachedStructSize = 0;
					CachedStructAlignment = 0;
					CachedEntrySize = 0;
					
					Identifiers.Empty();
					IdentifierHashes.Empty();

					WeakTypeScriptStruct = nullptr;
					TypeHash = INDEX_NONE;
				}

				void Init(const UScriptStruct* InStruct)
				{
					CachedStructSize = InStruct->GetPropertiesSize();
					CachedStructAlignment = InStruct->GetMinAlignment();
					CachedEntrySize = Align(CachedStructSize, CachedStructAlignment);
					BlockSize = (CachedEntrySize * NumEntriesPerBlock);

					WeakTypeScriptStruct = const_cast<UScriptStruct*>(InStruct);
					TypeHash = GetTypeHash(InStruct);

					// Read off the struct, not its C++ ops: Blueprint user-defined structs have none, and the link step mirrors the same answers onto the flags
					bRequiresDestructor = (InStruct->StructFlags & STRUCT_NoDestructor) == 0;
					bIsPOD = (InStruct->StructFlags & STRUCT_IsPlainOldData) != 0;
					// POD only vouches for copies; zero-constructibility is a separate claim (a forced-POD type may default-construct to non-zero values, e.g. an identity transform)
					bZeroConstructible = (InStruct->StructFlags & STRUCT_ZeroConstructor) != 0;
				}


				template<typename ClassAllocatorType>
				static typename TEnableIf<std::is_same_v<ClassAllocatorType, FAnimStackAllocator>, void*>::Type AllocateMemory(SIZE_T Count, uint32 Alignment)
				{
					return FMemStack::Get().Alloc(Count, Alignment);
				}
				
				template<typename ClassAllocatorType>
				static typename TEnableIf<std::is_same_v<ClassAllocatorType, FDefaultAllocator>, void*>::Type AllocateMemory(SIZE_T Count, uint32 Alignment)
				{
					return FMemory::Malloc(Count, Alignment);
				}

				template<typename ClassAllocatorType>
				static typename TEnableIf<std::is_same_v<ClassAllocatorType, FAnimStackAllocator>, void>::Type FreeMemory(void* Memory) { /** Nothing to do here StackAllocator is 'freed' automatically */ }

				template<typename ClassAllocatorType>
				static typename TEnableIf<std::is_same_v<ClassAllocatorType, FDefaultAllocator>, void>::Type FreeMemory(void* Memory)
				{
					return FMemory::Free(Memory);
				}
				
				void AllocateBlock()
				{
					FAttributeBlock BlockMemory = static_cast<uint8*>(AllocateMemory<AllocatorType>(BlockSize, CachedStructAlignment));
					// An aligned block with an aligned entry stride keeps every entry aligned
					checkSlow(IsAligned(BlockMemory, CachedStructAlignment));

					AllocatedBlocks.Add(BlockMemory);
					NumUsedEntriesInNewestBlock = 0;
				}

				void FreeMemory()
				{
					// The type can be gone before its last container is (a deleted or garbage Blueprint struct); then only the blocks are released
					if (const UScriptStruct* ScriptStruct = GetDestructibleScriptStruct())
					{
						for (FAttributeReference& Value : Values)
						{
							ScriptStruct->DestroyStruct(Value.GetPtr<void>(), 1);
						}
					}

					for (const FAttributeBlock& Block : AllocatedBlocks)
					{
						FreeMemory<AllocatorType>(Block);
					}
				}

				void PreAllocate(int32 NumRequiredEntries)
				{
					int32 NumAvailableEntries = FreeEntries.Num();
					if (!AllocatedBlocks.IsEmpty())
					{
						NumAvailableEntries += NumEntriesPerBlock - NumUsedEntriesInNewestBlock;
					}

					while (NumAvailableEntries < NumRequiredEntries)
					{
						// Spill the newest block's remaining span to the free list so allocating the next block cannot orphan it
						if (!AllocatedBlocks.IsEmpty())
						{
							uint8* Entry = AllocatedBlocks.Last() + (NumUsedEntriesInNewestBlock * CachedEntrySize);
							for (int32 Index = NumUsedEntriesInNewestBlock; Index < NumEntriesPerBlock; ++Index)
							{
								FreeEntries.Push(Entry);
								Entry += CachedEntrySize;
							}
						}

						AllocateBlock();
						NumAvailableEntries += NumEntriesPerBlock;
					}
				}

				uint8* AllocateEntry()
				{
					// Recycle freed entries first, otherwise bump-allocate from the newest block
					if (!FreeEntries.IsEmpty())
					{
						return FreeEntries.Pop(EAllowShrinking::No);
					}

					if (AllocatedBlocks.IsEmpty() || NumUsedEntriesInNewestBlock == NumEntriesPerBlock)
					{
						AllocateBlock();
					}

					uint8* Entry = AllocatedBlocks.Last() + (NumUsedEntriesInNewestBlock * CachedEntrySize);
					++NumUsedEntriesInNewestBlock;
					return Entry;
				}

				void FreeEntry(FAttributeEntry EntryPtr)
				{
					check(EntryPtr);

					if (const UScriptStruct* ScriptStruct = GetDestructibleScriptStruct())
					{
						ScriptStruct->DestroyStruct(EntryPtr);
					}

					FreeEntries.Push(EntryPtr);
				}

				/** The type to run destructors through, or null when the type needs none or is being destroyed itself (same guard as FInstancedStruct) */
				const UScriptStruct* GetDestructibleScriptStruct() const
				{
					if (!bRequiresDestructor)
					{
						return nullptr;
					}
					const UScriptStruct* ScriptStruct = WeakTypeScriptStruct.Get();
					if (!ScriptStruct || ScriptStruct->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed | RF_MirroredGarbage))
					{
						return nullptr;
					}
					return ScriptStruct;
				}

				FAttributeTypeEntry() = default;

				/** Entries own their blocks: they move, never copy */
				FAttributeTypeEntry(const FAttributeTypeEntry&) = delete;
				FAttributeTypeEntry& operator=(const FAttributeTypeEntry&) = delete;
				FAttributeTypeEntry(FAttributeTypeEntry&& Other) { MoveFrom(Other); }
				FAttributeTypeEntry& operator=(FAttributeTypeEntry&& Other)
				{
					if (&Other != this)
					{
						MoveFrom(Other);
					}
					return *this;
				}

				~FAttributeTypeEntry()
				{
					Reset();
				}

				/** Leading so the container's type-index scan touches only the front of each entry */
				uint32 TypeHash = INDEX_NONE;
				int32 CachedStructSize = 0;
				int32 CachedStructAlignment = 0;
				int32 CachedEntrySize = 0;
				int32 BlockSize = 0;
				/** Bump cursor into the newest block; earlier blocks are fully handed out or recycled through the free list */
				int32 NumUsedEntriesInNewestBlock = 0;
				static constexpr int32 NumEntriesPerBlock = 16;
				uint8 bRequiresDestructor : 1 = false;
				uint8 bIsPOD : 1 = false;
				uint8 bZeroConstructible : 1 = false;
				TWeakObjectPtr<UScriptStruct> WeakTypeScriptStruct;

				/** Per-entry bookkeeping, scanned on lookups */
				TArray<uint32, BookkeepingAllocator> IdentifierHashes;
				TArray<FAttributeId, BookkeepingAllocator> Identifiers;
				TArray<FAttributeReference, BookkeepingAllocator> Values;

				/** Entry memory blocks and recycled entries */
				TArray<FAttributeBlock, BookkeepingAllocator> AllocatedBlocks;
				TArray<FAttributeEntry, BookkeepingAllocator> FreeEntries;
			};

			TArray<FAttributeTypeEntry> TypeEntries;
			TArray<TWeakObjectPtr<UScriptStruct>> UniqueTypes;

			template <typename OtherBoneIndexType, typename OtherAllocator>
			friend struct TAttributeContainer;

			template<class OtherBoneIndexType, typename OtherAllocator>
			friend struct TAttributeContainerAccessor;

			friend struct Attributes;
		};
	}
}
