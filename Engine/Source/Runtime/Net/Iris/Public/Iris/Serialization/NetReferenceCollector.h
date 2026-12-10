// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Iris/Core/NetObjectReference.h"
#include "Iris/Serialization/NetSerializer.h"
#include "Iris/ReplicationState/ReplicationStateDescriptor.h"

namespace UE::Net
{

struct FQuantizedObjectReference;

enum class ENetReferenceCollectorTraits : uint32
{
	None								= 0U,
	IncludeInvalidReferences			= 1U,
	OnlyCollectReferencesThatCanBeExported = IncludeInvalidReferences << 1U,
};
ENUM_CLASS_FLAGS(ENetReferenceCollectorTraits);

class FNetReferenceCollector
{
public:
	struct FReferenceInfo
	{
		FNetReferenceInfo Info;
		FNetObjectReference Reference;
		FNetSerializerChangeMaskParam ChangeMaskInfo;
	};

	typedef TArray<FReferenceInfo, TInlineAllocator<32>> FReferenceInfoArray;

public:
	FNetReferenceCollector() : Traits(ENetReferenceCollectorTraits::None) {}
	explicit FNetReferenceCollector(ENetReferenceCollectorTraits InTraits) : Traits(InTraits) {}
	
	IRISCORE_API void Add(const FNetReferenceInfo& ReferenceInfo, const FQuantizedObjectReference& Reference, const FNetSerializerChangeMaskParam& ChangeMaskInfo);

	const FReferenceInfoArray& GetCollectedReferences() const { return ReferenceInfos; }

	void Reset() { ReferenceInfos.Reset(); }

private:
	FReferenceInfoArray ReferenceInfos;	
	const ENetReferenceCollectorTraits Traits;
};

}
