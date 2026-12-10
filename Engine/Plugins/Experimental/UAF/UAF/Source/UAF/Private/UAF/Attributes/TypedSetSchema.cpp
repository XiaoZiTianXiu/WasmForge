// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Attributes/TypedSetSchema.h"

#include "Algo/BinarySearch.h"
#include "Algo/Sort.h"
#include "UAF/Attributes/UAFAttributeSchema.h"

namespace UE::UAF
{
	FTypedSetSchema::FTypedSetSchema(FNamedSetSchema& InNamedSet, TNonNullPtr<const UScriptStruct> InType, uint8* InStreams, TConstArrayView<FAttributeDescription> InSetAttributes, TConstArrayView<FName> InBindingAttributes)
		: Type(InType)
		, NamedSet(InNamedSet)
	{
		const int32 NumAttributes = InSetAttributes.Num();

		if (NumAttributes == 0)
		{
			return;
		}
		
		// Streams are ordered in terms of decreasing alignment to avoid padding.
		static_assert(decltype(AttributeNameToIndexMap)::GetTypeAlignment() <= decltype(AttributeKeys)::GetTypeAlignment());
		static_assert(decltype(AttributeNames)::GetTypeAlignment() <= decltype(AttributeNameToIndexMap)::GetTypeAlignment());
		static_assert(decltype(ParentAttributeIndices)::GetTypeAlignment() <= decltype(AttributeNames)::GetTypeAlignment());
		static_assert(decltype(BindingIndices)::GetTypeAlignment() <= decltype(ParentAttributeIndices)::GetTypeAlignment());
		static_assert(decltype(BindingIndexToSetIndexMap)::GetTypeAlignment() <= decltype(BindingIndices)::GetTypeAlignment());
		
		uint8* StreamData = InStreams;

		AttributeKeys = TArrayView<FAttributeSetKey>(reinterpret_cast<FAttributeSetKey*>(StreamData), NumAttributes);
		StreamData += sizeof(FAttributeSetKey) * NumAttributes;
		
		AttributeNameToIndexMap = TArrayView<TTuple<FName, uint16>>(reinterpret_cast<TTuple<FName, uint16>*>(StreamData), NumAttributes);
		StreamData += sizeof(TTuple<FName, uint16>) * NumAttributes;
		
		AttributeNames = TArrayView<FName>(reinterpret_cast<FName*>(StreamData), NumAttributes);
		StreamData += sizeof(FName) * NumAttributes;

		ParentAttributeIndices = TArrayView<uint16>(reinterpret_cast<uint16*>(StreamData), NumAttributes);
		StreamData += sizeof(uint16) * NumAttributes;
		
		BindingIndices = TArrayView<uint16>(reinterpret_cast<uint16*>(StreamData), NumAttributes);
		StreamData += sizeof(uint16) * NumAttributes;

		BindingIndexToSetIndexMap = TArrayView<uint16>(reinterpret_cast<uint16*>(StreamData), InBindingAttributes.Num());
		StreamData += sizeof(uint16) * InBindingAttributes.Num();

		check(Align(static_cast<size_t>(StreamData - InStreams), StreamAlignment) == GetStreamBytes(NumAttributes, InBindingAttributes.Num()));

		TArray<TTuple<FAttributeSetKey, int32>> AttributeKeyToSourceIndexMap;
		AttributeKeyToSourceIndexMap.AddUninitialized(NumAttributes);

		for (int32 SourceAttributeIndex = 0; SourceAttributeIndex < NumAttributes; ++SourceAttributeIndex)
		{
			const FAttributeDescription& Attribute = InSetAttributes[SourceAttributeIndex];

			check(Attribute.Type == Type);
			check(!Attribute.Name.IsNone());
			check(Attribute.LOD >= 0 && Attribute.LOD < 16);

			const FAttributeBindingIndex BindingIndex(InBindingAttributes.IndexOfByKey(Attribute.Name));
			check(BindingIndex.IsValid());

			FAttributeBindingIndex ParentBindingIndex;
			if (!Attribute.ParentName.IsNone())
			{
				ParentBindingIndex = FAttributeBindingIndex(InBindingAttributes.IndexOfByKey(Attribute.ParentName));
				check(ParentBindingIndex.IsValid());
			}

			const FAttributeSetKey AttributeKey(BindingIndex, ParentBindingIndex, Attribute.LOD);
			AttributeKeyToSourceIndexMap[SourceAttributeIndex] = MakeTuple(AttributeKey, SourceAttributeIndex);
		}

		// Sort by higher LOD first, then by parent hash, and by name hash
		AttributeKeyToSourceIndexMap.Sort([](const TTuple<FAttributeSetKey, int32>& EntryA, const TTuple<FAttributeSetKey, int32>& EntryB) { return EntryA.Key < EntryB.Key; });

		// Our streams are raw blob memory. The names have to start as None because the loop below searches
		// them for parents while it fills them, and the reverse map keeps INDEX_NONE for every binding index
		// this set doesn't hold. The other four streams are written in full so they need no priming.
		FMemory::Memzero(AttributeNames.GetData(), AttributeNames.Num() * sizeof(FName));
		FMemory::Memset(BindingIndexToSetIndexMap.GetData(), 0xFF, BindingIndexToSetIndexMap.Num() * sizeof(uint16));

		for (int32 AttributeIndex = 0; AttributeIndex < NumAttributes; ++AttributeIndex)
		{
			const TTuple<FAttributeSetKey, int32>& Entry = AttributeKeyToSourceIndexMap[AttributeIndex];
			const FName AttributeName = InSetAttributes[Entry.Value].Name;

			AttributeKeys[AttributeIndex] = Entry.Key;
			AttributeNames[AttributeIndex] = AttributeName;
			AttributeNameToIndexMap[AttributeIndex] = MakeTuple(AttributeName, static_cast<uint16>(AttributeIndex));

			const int32 BindingIndex = InBindingAttributes.IndexOfByKey(AttributeName);
			check(BindingIndex != INDEX_NONE);

			BindingIndexToSetIndexMap[BindingIndex] = AttributeIndex;
			BindingIndices[AttributeIndex] = BindingIndex;

			const FName ParentAttributeName = InSetAttributes[Entry.Value].ParentName;

			ParentAttributeIndices[AttributeIndex] = !ParentAttributeName.IsNone() ? AttributeNames.IndexOfByKey(ParentAttributeName) : INDEX_NONE;
			checkf(ParentAttributeIndices[AttributeIndex] == uint16(INDEX_NONE) || ParentAttributeIndices[AttributeIndex] < AttributeIndex, TEXT("Attributes should be sorted parent first"));
		}

		Algo::Sort(AttributeNameToIndexMap, [](const TTuple<FName, uint16>& EntryA, const TTuple<FName, uint16>& EntryB) { return EntryA.Key.FastLess(EntryB.Key); });
	}

	size_t FTypedSetSchema::GetStreamBytes(int32 InNumAttributes, int32 InNumBindingAttributes)
	{
		if (InNumAttributes == 0)
		{
			return 0;
		}

		const size_t StreamBytes =
			(sizeof(FAttributeSetKey) * InNumAttributes) +
			(sizeof(TTuple<FName, uint16>) * InNumAttributes) +
			(sizeof(FName) * InNumAttributes) +
			(sizeof(uint16) * InNumAttributes) +
			(sizeof(uint16) * InNumAttributes) +
			(sizeof(uint16) * InNumBindingAttributes);

		return Align(StreamBytes, StreamAlignment);
	}

	TNonNullPtr<const UUAFAttributeSchema> FTypedSetSchema::GetAttributeSchema() const
	{
		return NamedSet.GetAttributeSchema();
	}

	int32 FTypedSetSchema::GetLOD() const
	{
		return NamedSet.GetLOD();
	}

	int32 FTypedSetSchema::NumLODs() const
	{
		return NamedSet.SetNumLODs;
	}

	const FTypedSetSchema* FTypedSetSchema::AtLOD(int32 LOD) const
	{
		if (LOD < 0 || LOD >= NamedSet.SetNumLODs)
		{
			// Invalid LOD requested
			return nullptr;
		}

		const FTypedSetSchema* FirstLOD = this - NamedSet.LOD;
		return FirstLOD + LOD;
	}

	FAttributeSetKey FTypedSetSchema::FindKey(FName AttributeName) const
	{
		const int32 AttributeNameIndex = Algo::LowerBoundBy(AttributeNameToIndexMap, AttributeName, [](const TTuple<FName, uint16>& Entry) { return Entry.Key; }, FNameFastLess());
		if (AttributeNameIndex >= AttributeNameToIndexMap.Num())
		{
			// Attribute not found
			return FAttributeSetKey();
		}

		const TTuple<FName, uint16>& Entry = AttributeNameToIndexMap[AttributeNameIndex];
		if (Entry.Key != AttributeName)
		{
			// Attribute not found
			return FAttributeSetKey();
		}

		const int32 AttributeIndex = Entry.Value;
		if (AttributeIndex >= AttributeKeys.Num())
		{
			// Attribute not active in this LOD
			return FAttributeSetKey();
		}

		return AttributeKeys[AttributeIndex];
	}

	FName FTypedSetSchema::FindName(FAttributeSetKey AttributeKey) const
	{
		const int32 AttributeIndex = Algo::LowerBound(AttributeKeys, AttributeKey);
		if (AttributeIndex >= AttributeKeys.Num() || AttributeKeys[AttributeIndex] != AttributeKey)
		{
			// Attribute not found
			return NAME_None;
		}

		return AttributeNames[AttributeIndex];
	}

	FAttributeSetIndex FTypedSetSchema::FindIndex(FName AttributeName) const
	{
		const int32 AttributeNameIndex = Algo::LowerBoundBy(AttributeNameToIndexMap, AttributeName, [](const TTuple<FName, uint16>& Entry) { return Entry.Key; }, FNameFastLess());
		if (AttributeNameIndex >= AttributeNameToIndexMap.Num())
		{
			// Attribute not found
			return FAttributeSetIndex();
		}

		const TTuple<FName, uint16>& Entry = AttributeNameToIndexMap[AttributeNameIndex];
		if (Entry.Key != AttributeName)
		{
			// Attribute not found
			return FAttributeSetIndex();
		}

		const int32 AttributeIndex = Entry.Value;
		if (AttributeIndex >= AttributeKeys.Num())
		{
			// Attribute not active in this LOD
			return FAttributeSetIndex();
		}

		return FAttributeSetIndex(AttributeIndex);
	}

	FAttributeSetIndex FTypedSetSchema::FindIndex(FAttributeSetKey AttributeKey) const
	{
		const int32 AttributeIndex = Algo::LowerBound(AttributeKeys, AttributeKey);
		if (AttributeIndex >= AttributeKeys.Num() || AttributeKeys[AttributeIndex] != AttributeKey)
		{
			// Attribute not found
			return FAttributeSetIndex();
		}

		return FAttributeSetIndex(AttributeIndex);
	}

	FAttributeBindingIndex FTypedSetSchema::FindBindingIndex(FName AttributeName) const
	{
		// TODO: Store an array view of the attribute names directly within each typed set
		return GetAttributeSchema()->FindBindingIndex(AttributeName, Type);
	}
}
