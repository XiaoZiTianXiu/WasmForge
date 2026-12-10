// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "CoreTypes.h"
#include "Misc/TVariant.h"
#include "Serialization/StructuredArchiveSlots.h"
#include "UObject/ObjectResource.h"
#include "VerseVM/VVMContext.h"
#include "VerseVM/VVMRestValue.h"
#include "VerseVM/VVMWriteBarrier.h"

namespace Verse
{
template <typename T>
constexpr bool bAlwaysFalse = false;

struct FStructuredArchiveVisitor
{
	FStructuredArchiveVisitor(FAllocationContext InContext, FStructuredArchiveSlot InSlot)
		: Context(InContext)
		, Archive(InSlot.GetUnderlyingArchive())
		, CurrentSlot(TInPlaceType<FStructuredArchiveSlot>{}, InSlot)
	{
	}

	FStructuredArchiveVisitor(FAllocationContext InContext, FStructuredArchiveRecord InRecord)
		: Context(InContext)
		, Archive(InRecord.GetUnderlyingArchive())
		, CurrentSlot(TInPlaceType<FStructuredArchiveRecord>{}, InRecord)
	{
	}

	// Canonical visit methods.

	void Visit(VCell*& Value, const TCHAR* ElementName);
	void Visit(UObject*& Value, const TCHAR* ElementName);

	void Visit(VValue& Value, const TCHAR* ElementName);
	void Visit(VInt& Value, const TCHAR* ElementName);

	void Visit(bool& Value, const TCHAR* ElementName);
	void Visit(uint8& Value, const TCHAR* ElementName);
	void Visit(uint16& Value, const TCHAR* ElementName);
	void Visit(int32& Value, const TCHAR* ElementName);
	void Visit(uint32& Value, const TCHAR* ElementName);
	void Visit(double& Value, const TCHAR* ElementName);
	void Visit(FUtf8String& Value, const TCHAR* ElementName);
	void VisitBulkData(void* Data, uint64 DataSize, const TCHAR* ElementName);

	// Convenience methods. These forward to the canonical methods above.

	template <typename T>
	void Visit(TWriteBarrier<T>& Value, const TCHAR* ElementName)
	{
		if constexpr (TWriteBarrier<T>::bIsVValue)
		{
			T ScratchValue = Value.Get();
			Visit(ScratchValue, ElementName);
			if (IsLoading() || IsModifying())
			{
				Value.Set(Context, ScratchValue);
			}
		}
		else if constexpr (!TWriteBarrier<T>::bIsAux)
		{
			VCell* ScratchValue = Value.Get();
			Visit(ScratchValue, ElementName);
			if (IsLoading() || IsModifying())
			{
				Value.Set(Context, ScratchValue ? &ScratchValue->StaticCast<T>() : nullptr);
			}
		}
		else
		{
			static_assert(bAlwaysFalse<T>, "Cannot serialize TAux");
		}
	}

	void Visit(VRestValue& Value, const TCHAR* ElementName)
	{
		V_DIE_UNLESS(IsLoading() || !Value.CanDefQuickly());
		Visit(Value.Value, ElementName);
	}

	template <typename T>
	void Visit(T& Value, const TCHAR* ElementName)
	{
		VisitObject(ElementName, [this, &Value] {
			using Verse::Visit;
			Visit(*this, Value);
		});
	}

	template <typename T>
	void Visit(T Begin, T End, const TCHAR* ElementName)
	{
		VisitArray(ElementName, [this, &Begin, &End] {
			for (; Begin != End; ++Begin)
			{
				auto&& Element = *Begin;
				Visit(Element, TEXT(""));
			}
		});
	}

	template <typename T>
	void Visit(T* Values, uint64 Count, const TCHAR* ElementName)
	{
		Visit(Values, Values + Count, ElementName);
	}

	template <typename F>
	void VisitObject(const TCHAR* ElementName, const F& VisitFields)
	{
		WithSlot(Slot(ElementName).EnterRecord(), VisitFields);
	}

	template <typename F>
	void VisitArray(const TCHAR* ElementName, const F& VisitElements)
	{
		WithSlot(Slot(ElementName).EnterStream(), VisitElements);
	}

	FString GetArchiveName()
	{
		return Archive.GetArchiveName();
	}

	bool IsLoading()
	{
		return Archive.IsLoading();
	}

	bool IsModifying()
	{
		// this is the same check that `FArchiveUObject::SerializeObjectPtr` and other other BPVM archives seem to use for modifying
		return Archive.IsModifyingWeakAndStrongReferences();
	}

	FStructuredArchiveSlot Slot(const TCHAR* ElementName);

private:
	enum class EEncodedType : uint8
	{
		None,
		Cell,
		TransparentRef,
		Object,
		Char,
		Char32,
		Float,
		Int,

		Count,
	};

	// Read/Write the element type description
	static const TArray<FName, TFixedAllocator<uint32(EEncodedType::Count)>>& EncodedTypeNames();
	void WriteElementType(FStructuredArchiveRecord Record, EEncodedType EncodedType);
	EEncodedType ReadElementType(FStructuredArchiveRecord Record);

	// Read/Write a value
	// Modifying values uses WriteValueBody + IsModifying()
	void WriteValueBody(FStructuredArchiveRecord Record, VValue& InValue, bool bAllowBatch = false);
	VValue ReadValueBody(FStructuredArchiveRecord Record, EEncodedType EncodedType, bool bAllowBatch = false);

	template <typename SlotType, typename F>
	void WithSlot(SlotType Slot, const F& VisitSlot)
	{
		TVariant OriginalSlot = MoveTemp(CurrentSlot);
		CurrentSlot.Emplace<SlotType>(Slot);

		VisitSlot();

		CurrentSlot = MoveTemp(OriginalSlot);
	}

	FAllocationContext Context;
	FArchive& Archive;
	TVariant<FStructuredArchiveSlot, FStructuredArchiveRecord, FStructuredArchiveStream> CurrentSlot;
};

} // namespace Verse

#endif // WITH_VERSE_VM
