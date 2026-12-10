// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "Containers/StringFwd.h"
#include "VVMCell.h"
#include "VVMEnumeration.h"
#include "VVMGlobalTrivialEmergentTypePtr.h"
#include "VVMWriteBarrier.h"

namespace Verse
{
enum class EValueStringFormat;
struct VUniqueString;

struct VEnumerator : VHeapValue
{
	DECLARE_DERIVED_VCPPCLASSINFO(COREUOBJECT_API, VHeapValue);
	COREUOBJECT_API static TGlobalTrivialEmergentTypePtr<&StaticCppClassInfo> GlobalTrivialEmergentType;

	int32 GetIntValue() const { return IntValue; }

	void SetEnumeration(FAccessContext Context, VEnumeration* InEnumeration)
	{
		checkf(!Enumeration.Get(), TEXT("Cannot set VEnumerator::Enumeration after it is initialized."));
		Enumeration.Set(Context, InEnumeration);
	}
	VEnumeration* GetEnumeration() const
	{
		return Enumeration.Get();
	}
	VUniqueString* GetName() const
	{
		return Name.Get();
	}

	AUTORTFM_DISABLE static VEnumerator& New(FAllocationContext Context, VUniqueString* InName, int32 IntValue)
	{
		return *new (Context.AllocateFastCell(sizeof(VEnumerator))) VEnumerator(Context, InName, IntValue);
	}

	AUTORTFM_DISABLE COREUOBJECT_API void AppendToStringImpl(FAllocationContext Context, FUtf8StringBuilderBase& Builder, EValueStringFormat Format, TSet<const void*>& VisitedObjects, uint32 RecursionDepth);
	COREUOBJECT_API TSharedPtr<FJsonValue> ToJSONImpl(FRunningContext, EValueJSONFormat, TMap<const void*, EVisitState>& VisitedObjects, FToJsonCallback, uint32 RecursionDepth, FJsonObject* Defs);
	AUTORTFM_DISABLE static void SerializeLayout(FAllocationContext Context, VEnumerator*& This, FStructuredArchiveVisitor& Visitor);
	AUTORTFM_DISABLE void SerializeImpl(FAllocationContext Context, FStructuredArchiveVisitor& Visitor);

private:
	COREUOBJECT_API uint32 GetTypeHashImpl();

	AUTORTFM_DISABLE VEnumerator(FAllocationContext Context, VUniqueString* InName, int32 InIntValue)
		: VHeapValue(Context, &GlobalTrivialEmergentType.Get(Context))
		, Name(Context, InName)
		, IntValue(InIntValue)
	{
	}

	TWriteBarrier<VEnumeration> Enumeration;
	TWriteBarrier<VUniqueString> Name;
	int32 IntValue;
};

} // namespace Verse
#endif // WITH_VERSE_VM
