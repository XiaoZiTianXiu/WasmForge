// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "VerseVM/VVMGlobalTrivialEmergentTypePtr.h"
#include "VerseVM/VVMPackage.h"
#include "VerseVM/VVMType.h"
#include "VerseVM/VVMUniqueString.h"
#include "VerseVM/VVMVerseStruct.h"

class UVerseStruct;

namespace Verse
{

struct VProgram;
struct VPropertyType;

struct VTupleType : VType
{
	DECLARE_DERIVED_VCPPCLASSINFO(COREUOBJECT_API, VType);
	COREUOBJECT_API static TGlobalTrivialEmergentTypePtr<&StaticCppClassInfo> GlobalTrivialEmergentType;

	VUniqueString& GetMangledName() const { return *MangledName.Get(); }
	TArrayView<TWriteBarrier<VValue>> GetElements() { return {Elements, NumElements}; }

	AUTORTFM_DISABLE UVerseStruct* GetOrCreateUStruct(FAllocationContext Context, UPackage* Package, bool bIsInstanced);
	COREUOBJECT_API void AddUStruct(FAllocationContext, UPackage* Package, UVerseStruct* Struct);

	AUTORTFM_DISABLE COREUOBJECT_API static VTupleType& New(FAllocationContext Context, VProgram& Program, VUniqueString& InMangledName, int32 InNumElements, bool& bOutNew);

	static constexpr bool SerializeIdentity = false;
	AUTORTFM_DISABLE static void SerializeLayout(FAllocationContext Context, VTupleType*& This, FStructuredArchiveVisitor& Visitor);
	AUTORTFM_DISABLE void SerializeImpl(FAllocationContext Context, FStructuredArchiveVisitor& Visitor);

	AUTORTFM_DISABLE COREUOBJECT_API TSharedPtr<FJsonValue> ToJSONImpl(FRunningContext, EValueJSONFormat, TMap<const void*, EVisitState>& VisitedObjects, FToJsonCallback, uint32 RecursionDepth = 0, FJsonObject* Defs = nullptr);
	AUTORTFM_DISABLE COREUOBJECT_API VValue FromJSONImpl(FRunningContext, const FJsonValue&, EValueJSONFormat, FFromJsonCallback);

private:
	AUTORTFM_DISABLE VTupleType(FAllocationContext Context, VUniqueString& InMangledName, int32 InNumElements)
		: VType(Context, &GlobalTrivialEmergentType.Get(Context))
		, MangledName(Context, InMangledName)
		, NumElements(InNumElements)
	{
		for (int32 Index = 0; Index < NumElements; ++Index)
		{
			new (&Elements[Index]) TWriteBarrier<VValue>();
		}
	}

	AUTORTFM_DISABLE COREUOBJECT_API UVerseStruct* CreateUStruct(FAllocationContext Context, UPackage* Package, bool bIsInstanced);

	TWriteBarrier<VUniqueString> MangledName;

	struct FUStructMapKeyFuncs : TDefaultMapKeyFuncs<TWriteBarrier<VValue>, TWriteBarrier<VValue>, /*bInAllowDuplicateKeys*/ false>
	{
		static bool Matches(KeyInitType A, KeyInitType B) { return A == B; }
		static bool Matches(KeyInitType A, UPackage* B) { return A.Get() == B; }
		static uint32 GetKeyHash(KeyInitType Key) { return ::PointerHash(Key.Get().AsUObject()); }
		static uint32 GetKeyHash(UPackage* Key) { return ::PointerHash(Key); }
	};
	TMap<TWriteBarrier<VValue>, TWriteBarrier<VValue>, FDefaultSetAllocator, FUStructMapKeyFuncs> AssociatedUStructs;

	int32 NumElements;
	TWriteBarrier<VValue> Elements[];
};

inline UVerseStruct* VTupleType::GetOrCreateUStruct(FAllocationContext Context, UPackage* Package, bool bIsInstanced)
{
	if (TWriteBarrier<VValue>* Entry = AssociatedUStructs.Find({Context, Package}))
	{
		return CastChecked<UVerseStruct>(Entry->Get().AsUObject());
	}

	return CreateUStruct(Context, Package, bIsInstanced);
}

} // namespace Verse
#endif // WITH_VERSE_VM
