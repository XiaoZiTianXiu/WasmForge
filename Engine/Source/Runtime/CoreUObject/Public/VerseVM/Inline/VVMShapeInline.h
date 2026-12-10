// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "Templates/TypeHash.h"
#include "UObject/VerseValueProperty.h"
#include "VerseVM/Inline/VVMValueInline.h"
#include "VerseVM/VVMAccessor.h"
#include "VerseVM/VVMNativeProcedure.h"
#include "VerseVM/VVMShape.h"
#include "VerseVM/VVMUniqueString.h"
#include "VerseVM/VVMUnreachable.h"
#include "VerseVM/VVMWriteBarrier.h"

namespace Verse
{
inline VShape::VEntry::VEntry(const VShape::VEntry& Other)
	: Type(Other.Type)
{
	switch (Type)
	{
		case EFieldType::Offset:
			Index = Other.Index;
			break;
		case EFieldType::FProperty:
		case EFieldType::FPropertyVar:
		case EFieldType::FVerseProperty:
			UProperty = Other.UProperty;
			break;
		case EFieldType::Constant:
			new (&Value) TWriteBarrier<VValue>(Other.Value);
			break;
	}
}

inline bool VShape::VEntry::IsAccessor() const
{
	return Type == EFieldType::Constant && Value.Get().IsCellOfType<VAccessor>();
}

inline bool VShape::VEntry::IsMethod() const
{
	if (Type == EFieldType::Constant)
	{
		VValue EntryValue = Value.Follow();
		if (VFunction* EntryFunction = EntryValue.DynamicCast<VFunction>())
		{
			return !EntryFunction->HasSelf();
		}
	}
	return false;
}

inline VShape::VEntry::VEntry()
	: Index(0)
	, Type(EFieldType::Offset) {}

inline VShape::VEntry::VEntry(FProperty* InProperty, EFieldType InType)
	: UProperty(InProperty)
	, Type(InType) {}

inline VShape::VEntry::VEntry(FAccessContext Context, VValue InConstant)
	: Value(Context, InConstant)
	, Type(EFieldType::Constant) {}

inline bool VShape::VEntry::operator==(const VShape::VEntry& Other) const
{
	if (Type != Other.Type)
	{
		return false;
	}
	switch (Type)
	{
		case EFieldType::Offset:
			return Index == Other.Index;
		case EFieldType::FProperty:
		case EFieldType::FPropertyVar:
		case EFieldType::FVerseProperty:
			return UProperty == Other.UProperty;
		case EFieldType::Constant:
		{
			ECompares Cmp = VValue::Equal(FAllocationContext(FRunningContextPromise()), Value.Get(), Other.Value.Get(),
				[](VValue Left, VValue Right) {
					checkSlow(!Left.IsPlaceholder());
					checkSlow(!Right.IsPlaceholder());
				});
			return Cmp == ECompares::Eq;
		}
	}
}

inline bool VShape::FFieldsMapKeyFuncs::Matches(KeyInitType A, KeyInitType B)
{
	return A == B;
}

inline bool VShape::FFieldsMapKeyFuncs::Matches(KeyInitType A, const VUniqueString& B)
{
	return *(A.Get()) == B;
}

inline uint32 VShape::FFieldsMapKeyFuncs::GetKeyHash(KeyInitType Key)
{
	return GetTypeHash(Key);
}

inline uint32 VShape::FFieldsMapKeyFuncs::GetKeyHash(const VUniqueString& Key)
{
	return GetTypeHash(Key);
}

inline const VShape::VEntry* VShape::GetField(const VUniqueString& Name) const
{
	return Fields.FindByHash(GetTypeHash(Name), Name);
}

inline const VShape::VEntry& VShape::GetField(int32 FieldIndex) const
{
	return Fields.Get(FSetElementId::FromInteger(FieldIndex)).Value;
}

inline uint64 VShape::GetNumFields() const
{
	return Fields.Num();
}

inline bool VShape::operator==(const VShape& Other) const
{
	return Fields.OrderIndependentCompareEqual(Other.Fields);
}

AUTORTFM_DISABLE inline uint32 GetTypeHash(const VShape::VEntry& Field)
{
	switch (Field.Type)
	{
		case Verse::EFieldType::Offset:
			return HashCombineFast(::GetTypeHash(static_cast<int8>(Field.Type)), ::GetTypeHash(Field.Index));
		case Verse::EFieldType::Constant:
			return HashCombineFast(::GetTypeHash(static_cast<int8>(Field.Type)), GetTypeHash(Field.Value.Get()));
		case Verse::EFieldType::FProperty:
		case Verse::EFieldType::FPropertyVar:
		case Verse::EFieldType::FVerseProperty:
		default:
			VERSE_UNREACHABLE();
	}
}

AUTORTFM_DISABLE inline uint32 GetTypeHash(const VShape& Shape)
{
	uint32 Hash = 0;
	for (const auto& It : Shape.Fields)
	{
		Hash = HashCombineFast(Hash, GetTypeHash(It.Key));
		Hash = HashCombineFast(Hash, GetTypeHash(It.Value));
	}
	return Hash;
}

} // namespace Verse
#endif // WITH_VERSE_VM
