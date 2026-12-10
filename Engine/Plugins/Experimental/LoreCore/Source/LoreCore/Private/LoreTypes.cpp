// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreTypes.h"

#include "LoreLog.h"
#include "String/BytesToHex.h"
#include "String/HexToBytes.h"

namespace
{

/** UTF8CHAR is a distinct type from ANSICHAR, so the two spellings of a byte need a cast. */
const char* AsNativePtr(const UTF8CHAR* InBytes)
{
	return reinterpret_cast<const char*>(InBytes);
}

const UTF8CHAR* AsUtf8Ptr(const char* InBytes)
{
	return reinterpret_cast<const UTF8CHAR*>(InBytes);
}

/**
 * Allocates and copies, so the result owns its bytes.
 */
lore_string_t CopySpan(const char* InBytes, uintptr_t InLength)
{
	if (InBytes == nullptr || InLength == 0)
	{
		return lore_string_t{ nullptr, 0 };
	}

	void* Copy = FMemory::Malloc(InLength);
	FMemory::Memcpy(Copy, InBytes, InLength);

	return lore_string_t{ static_cast<const char*>(Copy), InLength };
}

/** Releases a span produced by CopySpan and leaves it empty rather than dangling. */
void FreeSpan(lore_string_t& InOutSpan)
{
	if (InOutSpan.string != nullptr)
	{
		// The pointer is const because LoreLib's is; ours is owned and writable.
		FMemory::Free(const_cast<char*>(InOutSpan.string));
	}

	InOutSpan = lore_string_t{ nullptr, 0 };
}

bool IsHexDigit(TCHAR InChar)
{
	return (InChar >= TEXT('0') && InChar <= TEXT('9'))
		|| (InChar >= TEXT('a') && InChar <= TEXT('f'))
		|| (InChar >= TEXT('A') && InChar <= TEXT('F'));
}

} // namespace

FLoreString::FLoreString(FStringView InString)
{
	if (InString.IsEmpty())
	{
		return;
	}

	const auto Converted = StringCast<UTF8CHAR>(InString.GetData(), InString.Len());
	Data = CopySpan(AsNativePtr(Converted.Get()), StaticCast<uintptr_t>(Converted.Length()));
}

FLoreString::~FLoreString()
{
	FreeSpan(Data);
}

FLoreString::FLoreString(const FLoreString& Other)
	: Data(CopySpan(Other.Data.string, Other.Data.length))
{
}

FLoreString::FLoreString(FLoreString&& Other)
	: Data(Other.Data)
{
	Other.Data = lore_string_t{ nullptr, 0 };
}

FLoreString& FLoreString::operator=(const FLoreString& Other)
{
	if (this != &Other)
	{
		// Copy before releasing, so a failure part-way leaves the old bytes intact.
		const lore_string_t Copied = CopySpan(Other.Data.string, Other.Data.length);
		FreeSpan(Data);
		Data = Copied;
	}

	return *this;
}

FLoreString& FLoreString::operator=(FLoreString&& Other)
{
	if (this != &Other)
	{
		FreeSpan(Data);
		Data = Other.Data;
		Other.Data = lore_string_t{ nullptr, 0 };
	}

	return *this;
}

TArray<uint8> FLoreBinaryView::ToArray() const
{
	const int32 Count = NumBytes();

	TArray<uint8> Bytes;
	Bytes.SetNumUninitialized(Count);

	if (Count > 0)
	{
		FMemory::Memcpy(Bytes.GetData(), Data.payload, StaticCast<SIZE_T>(Count));
	}

	return Bytes;
}

TArray<uint8> FLoreBytesView::ToArray() const
{
	const int32 Count = NumBytes();

	TArray<uint8> Bytes;
	Bytes.SetNumUninitialized(Count);

	if (Count > 0)
	{
		FMemory::Memcpy(Bytes.GetData(), Data.ptr, StaticCast<SIZE_T>(Count));
	}

	return Bytes;
}

TArray<bool> FLoreUint8ArrayView::ToArray() const
{
	const int32 Count = Num();

	TArray<bool> Bools;
	Bools.Reserve(Count);

	for (int32 Index = 0; Index < Count; ++Index)
	{
		Bools.Add(Data.ptr[Index] != 0);
	}

	return Bools;
}

FLoreMetadataTypeArray::FLoreMetadataTypeArray(TConstArrayView<lore_metadata_type_t> InTypes)
	: Data(InTypes.GetData(), InTypes.Num())
{
}

FLoreMetadataTypeArray::operator lore_metadata_type_array_t() const&
{
	if (Data.IsEmpty())
	{
		return lore_metadata_type_array_t{ nullptr, 0 };
	}

	return lore_metadata_type_array_t{ Data.GetData(), StaticCast<uintptr_t>(Data.Num()) };
}

FString FLoreStringView::ToString() const
{
	if (Data.string == nullptr || Data.length == 0)
	{
		return FString();
	}

	const int32 Length = IntCastChecked<int32>(Data.length);
	const auto  Wide   = StrCast<TCHAR, 256>(AsUtf8Ptr(Data.string), Length);

	return FString::ConstructFromPtrSize(Wide.Get(), Wide.Length());
}

void FLoreStringView::AppendTo(FStringBuilderBase& OutBuilder, FLoreStringView InString)
{
	if (InString.Data.string == nullptr || InString.Data.length == 0)
	{
		return;
	}

	OutBuilder.Append(AsUtf8Ptr(InString.Data.string), IntCastChecked<int32>(InString.Data.length));
}

TArray<FString> FLoreStringArrayView::ToArray() const
{
	const int32 Count = Num();

	TArray<FString> Strings;
	Strings.Reserve(Count);

	for (int32 Index = 0; Index < Count; ++Index)
	{
		Strings.Emplace(FLoreStringView(Data.ptr[Index]).ToString());
	}

	return Strings;
}

FLoreStringArray::FLoreStringArray(TConstArrayView<FString> InStrings)
{
	Data.Reserve(InStrings.Num());
	for (const FString& String : InStrings)
	{
		Data.Emplace(String);
	}
}

FLoreStringArray::operator lore_string_array_t() const&
{
	if (Data.IsEmpty())
	{
		return lore_string_array_t{ nullptr, 0 };
	}

	return lore_string_array_t{ reinterpret_cast<const lore_string_t*>(Data.GetData()),
								StaticCast<uintptr_t>(Data.Num()) };
}

namespace LoreCore::Private
{

FString BytesToHexLower(TConstArrayView<uint8> Bytes)
{
	TStringBuilder<128> Builder;
	UE::String::BytesToHexLower(Bytes, Builder);

	return FString(Builder.ToView());
}

bool HexToBytes(FStringView Hex, TArrayView<uint8> OutBytes)
{
	if (Hex.Len() != OutBytes.Num() * 2)
	{
		return false;
	}

	for (const TCHAR Char : Hex)
	{
		if (!IsHexDigit(Char))
		{
			return false;
		}
	}

	UE::String::HexToBytes(Hex, OutBytes.GetData());

	return true;
}

// The warning comes first so it still reaches the log where ensures are compiled out.
//
// ensureAlways rather than ensure: every bad identifier in the module funnels through this one
// function, and a plain ensure fires once per call site, so only the first would ever report.

void ReportInvalidIdHex(FStringView Hex, int32 ExpectedNumBytes)
{
	UE_LOGF(LogLore, Warning,
		"'%.*ls' is not a %d-byte Lore identifier: expected %d hex digits, got %d. "
		"Returning an all zero identifier.",
		Hex.Len(), Hex.GetData(), ExpectedNumBytes, ExpectedNumBytes * 2, Hex.Len());

	ensureAlwaysMsgf(false,
		TEXT("Built a %d-byte Lore identifier from hex that does not parse; it is all zero."),
		ExpectedNumBytes);
}

void ReportInvalidIdBytes(int32 SuppliedNumBytes, int32 ExpectedNumBytes)
{
	UE_LOGF(LogLore, Warning,
		"A %d-byte Lore identifier cannot be built from %d bytes. "
		"Returning an all zero identifier.",
		ExpectedNumBytes, SuppliedNumBytes);

	ensureAlwaysMsgf(false,
		TEXT("Built a %d-byte Lore identifier from %d bytes; it is all zero."),
		ExpectedNumBytes, SuppliedNumBytes);
}

} // namespace LoreCore::Private

FLoreMetadata FLoreMetadata::MakeAddress(const FLoreAddress& InValue)
{
	FLoreMetadata Metadata;
	Metadata.Value.tag = LORE_METADATA_TYPE_ADDRESS;
	Metadata.Value.address = InValue;

	return Metadata;
}

FLoreMetadata FLoreMetadata::MakeBoolean(bool bInValue)
{
	FLoreMetadata Metadata;
	Metadata.Value.tag = LORE_METADATA_TYPE_BOOLEAN;
	Metadata.Value.boolean = StaticCast<uint8>(bInValue);

	return Metadata;
}

FLoreMetadata FLoreMetadata::MakeContext(const FLoreContext& InValue)
{
	FLoreMetadata Metadata;
	Metadata.Value.tag = LORE_METADATA_TYPE_CONTEXT;
	Metadata.Value.context = InValue;

	return Metadata;
}

FLoreMetadata FLoreMetadata::MakeHash(const FLoreHash& InValue)
{
	FLoreMetadata Metadata;
	Metadata.Value.tag = LORE_METADATA_TYPE_HASH;
	Metadata.Value.hash = InValue;

	return Metadata;
}

FLoreMetadata FLoreMetadata::MakeNumeric(uint64 InValue)
{
	FLoreMetadata Metadata;
	Metadata.Value.tag = LORE_METADATA_TYPE_NUMERIC;
	Metadata.Value.numeric = InValue;

	return Metadata;
}

// The union member is left zero for these two: the owned bytes are the value, and the span onto them
// is what the conversion fills in.

FLoreMetadata FLoreMetadata::MakeString(FStringView InValue)
{
	FLoreMetadata Metadata;
	Metadata.Value.tag = LORE_METADATA_TYPE_STRING;
	Metadata.String = FLoreString(InValue);

	return Metadata;
}

FLoreMetadata FLoreMetadata::MakeBinary(TConstArrayView<uint8> InValue)
{
	FLoreMetadata Metadata;
	Metadata.Value.tag = LORE_METADATA_TYPE_BINARY;
	Metadata.Binary = TArray<uint8>(InValue.GetData(), InValue.Num());

	return Metadata;
}

FLoreMetadata::operator lore_metadata_t() const&
{
	lore_metadata_t OutValue = Value;

	switch (static_cast<lore_metadata_type_t>(Value.tag))
	{
	case LORE_METADATA_TYPE_STRING:
		OutValue.string = String;
		break;

	case LORE_METADATA_TYPE_BINARY:
		OutValue.binary = Binary.IsEmpty()
			? lore_binary_t{ nullptr, 0 }
			: lore_binary_t{ Binary.GetData(), StaticCast<uintptr_t>(Binary.Num()) };
		break;

	default:
		break;
	}

	return OutValue;
}

FLoreRevisionTreeAddEntry& FLoreRevisionTreeAddEntry::SetName(FStringView InName) &
{
	Name = FLoreString(InName);

	return *this;
}

FLoreRevisionTreeAddEntry::operator lore_revision_tree_add_entry_t() const&
{
	lore_revision_tree_add_entry_t OutEntry = Entry;

	OutEntry.name = Name;

	return OutEntry;
}

FLoreRevisionTreeAddEntryArray::FLoreRevisionTreeAddEntryArray(
	TConstArrayView<FLoreRevisionTreeAddEntry> InEntries)
	: Entries(InEntries.GetData(), InEntries.Num())
{
	RebuildNativeEntries();
}

FLoreRevisionTreeAddEntryArray::FLoreRevisionTreeAddEntryArray(
	const FLoreRevisionTreeAddEntryArray& Other)
	: Entries(Other.Entries)
{
	RebuildNativeEntries();
}

FLoreRevisionTreeAddEntryArray::FLoreRevisionTreeAddEntryArray(
	FLoreRevisionTreeAddEntryArray&& Other)
	: Entries(MoveTemp(Other.Entries))
{
	Other.NativeEntries.Reset();
	RebuildNativeEntries();
}

FLoreRevisionTreeAddEntryArray& FLoreRevisionTreeAddEntryArray::operator=(
	const FLoreRevisionTreeAddEntryArray& Other)
{
	if (this != &Other)
	{
		Entries = Other.Entries;
		RebuildNativeEntries();
	}

	return *this;
}

FLoreRevisionTreeAddEntryArray& FLoreRevisionTreeAddEntryArray::operator=(
	FLoreRevisionTreeAddEntryArray&& Other)
{
	if (this != &Other)
	{
		Entries = MoveTemp(Other.Entries);
		Other.NativeEntries.Reset();
		RebuildNativeEntries();
	}

	return *this;
}

void FLoreRevisionTreeAddEntryArray::RebuildNativeEntries()
{
	NativeEntries.Reset(Entries.Num());
	for (const FLoreRevisionTreeAddEntry& Entry : Entries)
	{
		NativeEntries.Add(Entry);
	}
}

FLoreRevisionTreeAddEntryArray::operator lore_revision_tree_add_entry_array_t() const&
{
	if (NativeEntries.IsEmpty())
	{
		return lore_revision_tree_add_entry_array_t{ nullptr, 0 };
	}

	return lore_revision_tree_add_entry_array_t{ NativeEntries.GetData(),
												 StaticCast<uintptr_t>(NativeEntries.Num()) };
}

FLoreRevisionTreeDeleteEntryArray::FLoreRevisionTreeDeleteEntryArray(
	TConstArrayView<FLoreRevisionTreeDeleteEntry> InEntries)
	: Entries(InEntries.GetData(), InEntries.Num())
{
}

FLoreRevisionTreeDeleteEntryArray::operator lore_revision_tree_delete_entry_array_t() const&
{
	// The entry's only member is the native struct, so the elements already are native entries.
	static_assert(sizeof(FLoreRevisionTreeDeleteEntry) == sizeof(lore_revision_tree_delete_entry_t),
		"FLoreRevisionTreeDeleteEntry must stay layout-compatible with its native entry.");

	if (Entries.IsEmpty())
	{
		return lore_revision_tree_delete_entry_array_t{ nullptr, 0 };
	}

	return lore_revision_tree_delete_entry_array_t{
		reinterpret_cast<const lore_revision_tree_delete_entry_t*>(Entries.GetData()),
		StaticCast<uintptr_t>(Entries.Num()) };
}

FLoreRevisionTreeModifyEntryArray::FLoreRevisionTreeModifyEntryArray(
	TConstArrayView<FLoreRevisionTreeModifyEntry> InEntries)
	: Entries(InEntries.GetData(), InEntries.Num())
{
}

FLoreRevisionTreeModifyEntryArray::operator lore_revision_tree_modify_entry_array_t() const&
{
	// The entry's only member is the native struct, so the elements already are native entries.
	static_assert(sizeof(FLoreRevisionTreeModifyEntry) == sizeof(lore_revision_tree_modify_entry_t),
		"FLoreRevisionTreeModifyEntry must stay layout-compatible with its native entry.");

	if (Entries.IsEmpty())
	{
		return lore_revision_tree_modify_entry_array_t{ nullptr, 0 };
	}

	return lore_revision_tree_modify_entry_array_t{
		reinterpret_cast<const lore_revision_tree_modify_entry_t*>(Entries.GetData()),
		StaticCast<uintptr_t>(Entries.Num()) };
}

FLoreRevisionTreeMoveEntry& FLoreRevisionTreeMoveEntry::SetDestinationName(
	FStringView InDestinationName) &
{
	DestinationName = FLoreString(InDestinationName);

	return *this;
}

FLoreRevisionTreeMoveEntry::operator lore_revision_tree_move_entry_t() const&
{
	lore_revision_tree_move_entry_t OutEntry = Entry;

	OutEntry.dst_name = DestinationName;

	return OutEntry;
}

FLoreRevisionTreeMoveEntryArray::FLoreRevisionTreeMoveEntryArray(
	TConstArrayView<FLoreRevisionTreeMoveEntry> InEntries)
	: Entries(InEntries.GetData(), InEntries.Num())
{
	RebuildNativeEntries();
}

FLoreRevisionTreeMoveEntryArray::FLoreRevisionTreeMoveEntryArray(
	const FLoreRevisionTreeMoveEntryArray& Other)
	: Entries(Other.Entries)
{
	RebuildNativeEntries();
}

FLoreRevisionTreeMoveEntryArray::FLoreRevisionTreeMoveEntryArray(
	FLoreRevisionTreeMoveEntryArray&& Other)
	: Entries(MoveTemp(Other.Entries))
{
	Other.NativeEntries.Reset();
	RebuildNativeEntries();
}

FLoreRevisionTreeMoveEntryArray& FLoreRevisionTreeMoveEntryArray::operator=(
	const FLoreRevisionTreeMoveEntryArray& Other)
{
	if (this != &Other)
	{
		Entries = Other.Entries;
		RebuildNativeEntries();
	}

	return *this;
}

FLoreRevisionTreeMoveEntryArray& FLoreRevisionTreeMoveEntryArray::operator=(
	FLoreRevisionTreeMoveEntryArray&& Other)
{
	if (this != &Other)
	{
		Entries = MoveTemp(Other.Entries);
		Other.NativeEntries.Reset();
		RebuildNativeEntries();
	}

	return *this;
}

void FLoreRevisionTreeMoveEntryArray::RebuildNativeEntries()
{
	NativeEntries.Reset(Entries.Num());
	for (const FLoreRevisionTreeMoveEntry& Entry : Entries)
	{
		NativeEntries.Add(Entry);
	}
}

FLoreRevisionTreeMoveEntryArray::operator lore_revision_tree_move_entry_array_t() const&
{
	if (NativeEntries.IsEmpty())
	{
		return lore_revision_tree_move_entry_array_t{ nullptr, 0 };
	}

	return lore_revision_tree_move_entry_array_t{ NativeEntries.GetData(),
												  StaticCast<uintptr_t>(NativeEntries.Num()) };
}

FLoreRevisionTreeMetadataSetEntry& FLoreRevisionTreeMetadataSetEntry::SetKey(FStringView InKey) &
{
	Key = FLoreString(InKey);

	return *this;
}

FLoreRevisionTreeMetadataSetEntry& FLoreRevisionTreeMetadataSetEntry::SetValue(
	const FLoreMetadata& InValue) &
{
	Value = InValue;

	return *this;
}

FLoreRevisionTreeMetadataSetEntry::operator lore_revision_tree_metadata_set_entry_t() const&
{
	lore_revision_tree_metadata_set_entry_t OutEntry = Entry;

	OutEntry.key = Key;
	OutEntry.value = Value;

	return OutEntry;
}

FLoreRevisionTreeMetadataSetEntryArray::FLoreRevisionTreeMetadataSetEntryArray(
	TConstArrayView<FLoreRevisionTreeMetadataSetEntry> InEntries)
	: Entries(InEntries.GetData(), InEntries.Num())
{
	RebuildNativeEntries();
}

FLoreRevisionTreeMetadataSetEntryArray::FLoreRevisionTreeMetadataSetEntryArray(
	const FLoreRevisionTreeMetadataSetEntryArray& Other)
	: Entries(Other.Entries)
{
	RebuildNativeEntries();
}

FLoreRevisionTreeMetadataSetEntryArray::FLoreRevisionTreeMetadataSetEntryArray(
	FLoreRevisionTreeMetadataSetEntryArray&& Other)
	: Entries(MoveTemp(Other.Entries))
{
	Other.NativeEntries.Reset();
	RebuildNativeEntries();
}

FLoreRevisionTreeMetadataSetEntryArray& FLoreRevisionTreeMetadataSetEntryArray::operator=(
	const FLoreRevisionTreeMetadataSetEntryArray& Other)
{
	if (this != &Other)
	{
		Entries = Other.Entries;
		RebuildNativeEntries();
	}

	return *this;
}

FLoreRevisionTreeMetadataSetEntryArray& FLoreRevisionTreeMetadataSetEntryArray::operator=(
	FLoreRevisionTreeMetadataSetEntryArray&& Other)
{
	if (this != &Other)
	{
		Entries = MoveTemp(Other.Entries);
		Other.NativeEntries.Reset();
		RebuildNativeEntries();
	}

	return *this;
}

void FLoreRevisionTreeMetadataSetEntryArray::RebuildNativeEntries()
{
	NativeEntries.Reset(Entries.Num());
	for (const FLoreRevisionTreeMetadataSetEntry& Entry : Entries)
	{
		NativeEntries.Add(Entry);
	}
}

FLoreRevisionTreeMetadataSetEntryArray::operator lore_revision_tree_metadata_set_entry_array_t() const&
{
	if (NativeEntries.IsEmpty())
	{
		return lore_revision_tree_metadata_set_entry_array_t{ nullptr, 0 };
	}

	return lore_revision_tree_metadata_set_entry_array_t{
		NativeEntries.GetData(), StaticCast<uintptr_t>(NativeEntries.Num())
	};
}

FLoreRevisionTreeMetadataGetEntry& FLoreRevisionTreeMetadataGetEntry::SetKey(FStringView InKey) &
{
	Key = FLoreString(InKey);

	return *this;
}

FLoreRevisionTreeMetadataGetEntry::operator lore_revision_tree_metadata_get_entry_t() const&
{
	lore_revision_tree_metadata_get_entry_t OutEntry = Entry;

	OutEntry.key = Key;

	return OutEntry;
}

FLoreRevisionTreeMetadataGetEntryArray::FLoreRevisionTreeMetadataGetEntryArray(
	TConstArrayView<FLoreRevisionTreeMetadataGetEntry> InEntries)
	: Entries(InEntries.GetData(), InEntries.Num())
{
	RebuildNativeEntries();
}

FLoreRevisionTreeMetadataGetEntryArray::FLoreRevisionTreeMetadataGetEntryArray(
	const FLoreRevisionTreeMetadataGetEntryArray& Other)
	: Entries(Other.Entries)
{
	RebuildNativeEntries();
}

FLoreRevisionTreeMetadataGetEntryArray::FLoreRevisionTreeMetadataGetEntryArray(
	FLoreRevisionTreeMetadataGetEntryArray&& Other)
	: Entries(MoveTemp(Other.Entries))
{
	Other.NativeEntries.Reset();
	RebuildNativeEntries();
}

FLoreRevisionTreeMetadataGetEntryArray& FLoreRevisionTreeMetadataGetEntryArray::operator=(
	const FLoreRevisionTreeMetadataGetEntryArray& Other)
{
	if (this != &Other)
	{
		Entries = Other.Entries;
		RebuildNativeEntries();
	}

	return *this;
}

FLoreRevisionTreeMetadataGetEntryArray& FLoreRevisionTreeMetadataGetEntryArray::operator=(
	FLoreRevisionTreeMetadataGetEntryArray&& Other)
{
	if (this != &Other)
	{
		Entries = MoveTemp(Other.Entries);
		Other.NativeEntries.Reset();
		RebuildNativeEntries();
	}

	return *this;
}

void FLoreRevisionTreeMetadataGetEntryArray::RebuildNativeEntries()
{
	NativeEntries.Reset(Entries.Num());
	for (const FLoreRevisionTreeMetadataGetEntry& Entry : Entries)
	{
		NativeEntries.Add(Entry);
	}
}

FLoreRevisionTreeMetadataGetEntryArray::operator lore_revision_tree_metadata_get_entry_array_t() const&
{
	if (NativeEntries.IsEmpty())
	{
		return lore_revision_tree_metadata_get_entry_array_t{ nullptr, 0 };
	}

	return lore_revision_tree_metadata_get_entry_array_t{
		NativeEntries.GetData(), StaticCast<uintptr_t>(NativeEntries.Num())
	};
}

FLoreRevisionTreeMetadataClearEntry& FLoreRevisionTreeMetadataClearEntry::SetKey(FStringView InKey) &
{
	Key = FLoreString(InKey);

	return *this;
}

FLoreRevisionTreeMetadataClearEntry::operator lore_revision_tree_metadata_clear_entry_t() const&
{
	lore_revision_tree_metadata_clear_entry_t OutEntry = Entry;

	OutEntry.key = Key;

	return OutEntry;
}

FLoreRevisionTreeMetadataClearEntryArray::FLoreRevisionTreeMetadataClearEntryArray(
	TConstArrayView<FLoreRevisionTreeMetadataClearEntry> InEntries)
	: Entries(InEntries.GetData(), InEntries.Num())
{
	RebuildNativeEntries();
}

FLoreRevisionTreeMetadataClearEntryArray::FLoreRevisionTreeMetadataClearEntryArray(
	const FLoreRevisionTreeMetadataClearEntryArray& Other)
	: Entries(Other.Entries)
{
	RebuildNativeEntries();
}

FLoreRevisionTreeMetadataClearEntryArray::FLoreRevisionTreeMetadataClearEntryArray(
	FLoreRevisionTreeMetadataClearEntryArray&& Other)
	: Entries(MoveTemp(Other.Entries))
{
	Other.NativeEntries.Reset();
	RebuildNativeEntries();
}

FLoreRevisionTreeMetadataClearEntryArray& FLoreRevisionTreeMetadataClearEntryArray::operator=(
	const FLoreRevisionTreeMetadataClearEntryArray& Other)
{
	if (this != &Other)
	{
		Entries = Other.Entries;
		RebuildNativeEntries();
	}

	return *this;
}

FLoreRevisionTreeMetadataClearEntryArray& FLoreRevisionTreeMetadataClearEntryArray::operator=(
	FLoreRevisionTreeMetadataClearEntryArray&& Other)
{
	if (this != &Other)
	{
		Entries = MoveTemp(Other.Entries);
		Other.NativeEntries.Reset();
		RebuildNativeEntries();
	}

	return *this;
}

void FLoreRevisionTreeMetadataClearEntryArray::RebuildNativeEntries()
{
	NativeEntries.Reset(Entries.Num());
	for (const FLoreRevisionTreeMetadataClearEntry& Entry : Entries)
	{
		NativeEntries.Add(Entry);
	}
}

FLoreRevisionTreeMetadataClearEntryArray::operator lore_revision_tree_metadata_clear_entry_array_t() const&
{
	if (NativeEntries.IsEmpty())
	{
		return lore_revision_tree_metadata_clear_entry_array_t{ nullptr, 0 };
	}

	return lore_revision_tree_metadata_clear_entry_array_t{
		NativeEntries.GetData(), StaticCast<uintptr_t>(NativeEntries.Num())
	};
}

FLoreStoragePutItem& FLoreStoragePutItem::SetData(TArray<uint8>&& InData) &
{
	Data = MoveTemp(InData);

	return *this;
}

FLoreStoragePutItem::operator lore_storage_put_item_t() const&
{
	lore_storage_put_item_t OutItem = Item;

	OutItem.data = Data.IsEmpty()
		? lore_bytes_t{ nullptr, 0 }
		: lore_bytes_t{ Data.GetData(), StaticCast<uintptr_t>(Data.Num()) };

	return OutItem;
}

FLoreStoragePutItemArray::FLoreStoragePutItemArray(TArray<FLoreStoragePutItem>&& InItems)
	: Items(MoveTemp(InItems))
{
	RebuildNativeItems();
}

FLoreStoragePutItemArray::FLoreStoragePutItemArray(const FLoreStoragePutItemArray& Other)
	: Items(Other.Items)
{
	RebuildNativeItems();
}

FLoreStoragePutItemArray::FLoreStoragePutItemArray(FLoreStoragePutItemArray&& Other)
	: Items(MoveTemp(Other.Items))
{
	Other.NativeItems.Reset();
	RebuildNativeItems();
}

FLoreStoragePutItemArray& FLoreStoragePutItemArray::operator=(const FLoreStoragePutItemArray& Other)
{
	if (this != &Other)
	{
		Items = Other.Items;
		RebuildNativeItems();
	}

	return *this;
}

FLoreStoragePutItemArray& FLoreStoragePutItemArray::operator=(FLoreStoragePutItemArray&& Other)
{
	if (this != &Other)
	{
		Items = MoveTemp(Other.Items);
		Other.NativeItems.Reset();
		RebuildNativeItems();
	}

	return *this;
}

void FLoreStoragePutItemArray::RebuildNativeItems()
{
	NativeItems.Reset(Items.Num());
	for (const FLoreStoragePutItem& Item : Items)
	{
		NativeItems.Add(Item);
	}
}

FLoreStoragePutItemArray::operator lore_storage_put_item_array_t() const&
{
	if (NativeItems.IsEmpty())
	{
		return lore_storage_put_item_array_t{ nullptr, 0 };
	}

	return lore_storage_put_item_array_t{ NativeItems.GetData(),
										 StaticCast<uintptr_t>(NativeItems.Num()) };
}

FLoreStorageGetItemArray::FLoreStorageGetItemArray(TConstArrayView<FLoreStorageGetItem> InItems)
	: Items(InItems.GetData(), InItems.Num())
{
}

FLoreStorageGetItemArray::operator lore_storage_get_item_array_t() const&
{
	// The item's only member is the native struct, so the elements already are native items.
	static_assert(sizeof(FLoreStorageGetItem) == sizeof(lore_storage_get_item_t),
		"FLoreStorageGetItem must stay layout-compatible with its native item.");

	if (Items.IsEmpty())
	{
		return lore_storage_get_item_array_t{ nullptr, 0 };
	}

	return lore_storage_get_item_array_t{
		reinterpret_cast<const lore_storage_get_item_t*>(Items.GetData()),
		StaticCast<uintptr_t>(Items.Num()) };
}

FLoreStorageGetResolvedItemArray::FLoreStorageGetResolvedItemArray(
	TConstArrayView<FLoreStorageGetResolvedItem> InItems)
	: Items(InItems.GetData(), InItems.Num())
{
}

FLoreStorageGetResolvedItemArray::operator lore_storage_get_resolved_item_array_t() const&
{
	// The item's only member is the native struct, so the elements already are native items.
	static_assert(sizeof(FLoreStorageGetResolvedItem) == sizeof(lore_storage_get_resolved_item_t),
		"FLoreStorageGetResolvedItem must stay layout-compatible with its native item.");

	if (Items.IsEmpty())
	{
		return lore_storage_get_resolved_item_array_t{ nullptr, 0 };
	}

	return lore_storage_get_resolved_item_array_t{
		reinterpret_cast<const lore_storage_get_resolved_item_t*>(Items.GetData()),
		StaticCast<uintptr_t>(Items.Num()) };
}

FLoreStoragePutResolvedItem& FLoreStoragePutResolvedItem::SetData(TArray<uint8>&& InData) &
{
	Data = MoveTemp(InData);

	return *this;
}

FLoreStoragePutResolvedItem::operator lore_storage_put_resolved_item_t() const&
{
	lore_storage_put_resolved_item_t OutItem = Item;

	OutItem.data = Data.IsEmpty()
		? lore_bytes_t{ nullptr, 0 }
		: lore_bytes_t{ Data.GetData(), StaticCast<uintptr_t>(Data.Num()) };

	return OutItem;
}

FLoreStoragePutResolvedItemArray::FLoreStoragePutResolvedItemArray(
	TArray<FLoreStoragePutResolvedItem>&& InItems)
	: Items(MoveTemp(InItems))
{
	RebuildNativeItems();
}

FLoreStoragePutResolvedItemArray::FLoreStoragePutResolvedItemArray(
	const FLoreStoragePutResolvedItemArray& Other)
	: Items(Other.Items)
{
	RebuildNativeItems();
}

FLoreStoragePutResolvedItemArray::FLoreStoragePutResolvedItemArray(
	FLoreStoragePutResolvedItemArray&& Other)
	: Items(MoveTemp(Other.Items))
{
	Other.NativeItems.Reset();
	RebuildNativeItems();
}

FLoreStoragePutResolvedItemArray& FLoreStoragePutResolvedItemArray::operator=(
	const FLoreStoragePutResolvedItemArray& Other)
{
	if (this != &Other)
	{
		Items = Other.Items;
		RebuildNativeItems();
	}

	return *this;
}

FLoreStoragePutResolvedItemArray& FLoreStoragePutResolvedItemArray::operator=(
	FLoreStoragePutResolvedItemArray&& Other)
{
	if (this != &Other)
	{
		Items = MoveTemp(Other.Items);
		Other.NativeItems.Reset();
		RebuildNativeItems();
	}

	return *this;
}

void FLoreStoragePutResolvedItemArray::RebuildNativeItems()
{
	NativeItems.Reset(Items.Num());
	for (const FLoreStoragePutResolvedItem& Item : Items)
	{
		NativeItems.Add(Item);
	}
}

FLoreStoragePutResolvedItemArray::operator lore_storage_put_resolved_item_array_t() const&
{
	if (NativeItems.IsEmpty())
	{
		return lore_storage_put_resolved_item_array_t{ nullptr, 0 };
	}

	return lore_storage_put_resolved_item_array_t{
		NativeItems.GetData(), StaticCast<uintptr_t>(NativeItems.Num())
	};
}

FLoreStorageGetMetadataItemArray::FLoreStorageGetMetadataItemArray(
	TConstArrayView<FLoreStorageGetMetadataItem> InItems)
	: Items(InItems.GetData(), InItems.Num())
{
}

FLoreStorageGetMetadataItemArray::operator lore_storage_get_metadata_item_array_t() const&
{
	// The item's only member is the native struct, so the elements already are native items.
	static_assert(sizeof(FLoreStorageGetMetadataItem) == sizeof(lore_storage_get_metadata_item_t),
		"FLoreStorageGetMetadataItem must stay layout-compatible with its native item.");

	if (Items.IsEmpty())
	{
		return lore_storage_get_metadata_item_array_t{ nullptr, 0 };
	}

	return lore_storage_get_metadata_item_array_t{
		reinterpret_cast<const lore_storage_get_metadata_item_t*>(Items.GetData()),
		StaticCast<uintptr_t>(Items.Num()) };
}

FLoreStorageObliterateItemArray::FLoreStorageObliterateItemArray(
	TConstArrayView<FLoreStorageObliterateItem> InItems)
	: Items(InItems.GetData(), InItems.Num())
{
}

FLoreStorageObliterateItemArray::operator lore_storage_obliterate_item_array_t() const&
{
	// The item's only member is the native struct, so the elements already are native items.
	static_assert(sizeof(FLoreStorageObliterateItem) == sizeof(lore_storage_obliterate_item_t),
		"FLoreStorageObliterateItem must stay layout-compatible with its native item.");

	if (Items.IsEmpty())
	{
		return lore_storage_obliterate_item_array_t{ nullptr, 0 };
	}

	return lore_storage_obliterate_item_array_t{
		reinterpret_cast<const lore_storage_obliterate_item_t*>(Items.GetData()),
		StaticCast<uintptr_t>(Items.Num()) };
}

FLoreStorageMutableLoadItemArray::FLoreStorageMutableLoadItemArray(
	TConstArrayView<FLoreStorageMutableLoadItem> InItems)
	: Items(InItems.GetData(), InItems.Num())
{
}

FLoreStorageMutableLoadItemArray::operator lore_storage_mutable_load_item_array_t() const&
{
	// The item's only member is the native struct, so the elements already are native items.
	static_assert(sizeof(FLoreStorageMutableLoadItem) == sizeof(lore_storage_mutable_load_item_t),
		"FLoreStorageMutableLoadItem must stay layout-compatible with its native item.");

	if (Items.IsEmpty())
	{
		return lore_storage_mutable_load_item_array_t{ nullptr, 0 };
	}

	return lore_storage_mutable_load_item_array_t{
		reinterpret_cast<const lore_storage_mutable_load_item_t*>(Items.GetData()),
		StaticCast<uintptr_t>(Items.Num()) };
}

FLoreStorageMutableStoreItemArray::FLoreStorageMutableStoreItemArray(
	TConstArrayView<FLoreStorageMutableStoreItem> InItems)
	: Items(InItems.GetData(), InItems.Num())
{
}

FLoreStorageMutableStoreItemArray::operator lore_storage_mutable_store_item_array_t() const&
{
	// The item's only member is the native struct, so the elements already are native items.
	static_assert(sizeof(FLoreStorageMutableStoreItem) == sizeof(lore_storage_mutable_store_item_t),
		"FLoreStorageMutableStoreItem must stay layout-compatible with its native item.");

	if (Items.IsEmpty())
	{
		return lore_storage_mutable_store_item_array_t{ nullptr, 0 };
	}

	return lore_storage_mutable_store_item_array_t{
		reinterpret_cast<const lore_storage_mutable_store_item_t*>(Items.GetData()),
		StaticCast<uintptr_t>(Items.Num()) };
}

FLoreStorageMutableCompareAndSwapItemArray::FLoreStorageMutableCompareAndSwapItemArray(
	TConstArrayView<FLoreStorageMutableCompareAndSwapItem> InItems)
	: Items(InItems.GetData(), InItems.Num())
{
}

FLoreStorageMutableCompareAndSwapItemArray::operator lore_storage_mutable_compare_and_swap_item_array_t() const&
{
	// The item's only member is the native struct, so the elements already are native items.
	static_assert(sizeof(FLoreStorageMutableCompareAndSwapItem)
			== sizeof(lore_storage_mutable_compare_and_swap_item_t),
		"FLoreStorageMutableCompareAndSwapItem must stay layout-compatible with its native item.");

	if (Items.IsEmpty())
	{
		return lore_storage_mutable_compare_and_swap_item_array_t{ nullptr, 0 };
	}

	return lore_storage_mutable_compare_and_swap_item_array_t{
		reinterpret_cast<const lore_storage_mutable_compare_and_swap_item_t*>(Items.GetData()),
		StaticCast<uintptr_t>(Items.Num()) };
}

FLoreStorageMutableListItemArray::FLoreStorageMutableListItemArray(
	TConstArrayView<FLoreStorageMutableListItem> InItems)
	: Items(InItems.GetData(), InItems.Num())
{
}

FLoreStorageMutableListItemArray::operator lore_storage_mutable_list_item_array_t() const&
{
	// The item's only member is the native struct, so the elements already are native items.
	static_assert(sizeof(FLoreStorageMutableListItem) == sizeof(lore_storage_mutable_list_item_t),
		"FLoreStorageMutableListItem must stay layout-compatible with its native item.");

	if (Items.IsEmpty())
	{
		return lore_storage_mutable_list_item_array_t{ nullptr, 0 };
	}

	return lore_storage_mutable_list_item_array_t{
		reinterpret_cast<const lore_storage_mutable_list_item_t*>(Items.GetData()),
		StaticCast<uintptr_t>(Items.Num()) };
}

FLoreStorageCopyItemArray::FLoreStorageCopyItemArray(TConstArrayView<FLoreStorageCopyItem> InItems)
	: Items(InItems.GetData(), InItems.Num())
{
}

FLoreStorageCopyItemArray::operator lore_storage_copy_item_array_t() const&
{
	// The item's only member is the native struct, so the elements already are native items.
	static_assert(sizeof(FLoreStorageCopyItem) == sizeof(lore_storage_copy_item_t),
		"FLoreStorageCopyItem must stay layout-compatible with its native item.");

	if (Items.IsEmpty())
	{
		return lore_storage_copy_item_array_t{ nullptr, 0 };
	}

	return lore_storage_copy_item_array_t{
		reinterpret_cast<const lore_storage_copy_item_t*>(Items.GetData()),
		StaticCast<uintptr_t>(Items.Num()) };
}

FLoreStoragePutFileItem& FLoreStoragePutFileItem::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreStoragePutFileItem::operator lore_storage_put_file_item_t() const&
{
	lore_storage_put_file_item_t OutItem = Item;

	OutItem.path = Path;

	return OutItem;
}

FLoreStoragePutFileItemArray::FLoreStoragePutFileItemArray(
	TConstArrayView<FLoreStoragePutFileItem> InItems)
	: Items(InItems.GetData(), InItems.Num())
{
	RebuildNativeItems();
}

FLoreStoragePutFileItemArray::FLoreStoragePutFileItemArray(
	const FLoreStoragePutFileItemArray& Other)
	: Items(Other.Items)
{
	RebuildNativeItems();
}

FLoreStoragePutFileItemArray::FLoreStoragePutFileItemArray(FLoreStoragePutFileItemArray&& Other)
	: Items(MoveTemp(Other.Items))
{
	Other.NativeItems.Reset();
	RebuildNativeItems();
}

FLoreStoragePutFileItemArray& FLoreStoragePutFileItemArray::operator=(
	const FLoreStoragePutFileItemArray& Other)
{
	if (this != &Other)
	{
		Items = Other.Items;
		RebuildNativeItems();
	}

	return *this;
}

FLoreStoragePutFileItemArray& FLoreStoragePutFileItemArray::operator=(
	FLoreStoragePutFileItemArray&& Other)
{
	if (this != &Other)
	{
		Items = MoveTemp(Other.Items);
		Other.NativeItems.Reset();
		RebuildNativeItems();
	}

	return *this;
}

void FLoreStoragePutFileItemArray::RebuildNativeItems()
{
	NativeItems.Reset(Items.Num());
	for (const FLoreStoragePutFileItem& Item : Items)
	{
		NativeItems.Add(Item);
	}
}

FLoreStoragePutFileItemArray::operator lore_storage_put_file_item_array_t() const&
{
	if (NativeItems.IsEmpty())
	{
		return lore_storage_put_file_item_array_t{ nullptr, 0 };
	}

	return lore_storage_put_file_item_array_t{ NativeItems.GetData(),
											   StaticCast<uintptr_t>(NativeItems.Num()) };
}

FLoreStorageGetFileItem& FLoreStorageGetFileItem::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreStorageGetFileItem::operator lore_storage_get_file_item_t() const&
{
	lore_storage_get_file_item_t OutItem = Item;

	OutItem.path = Path;

	return OutItem;
}

FLoreStorageGetFileItemArray::FLoreStorageGetFileItemArray(
	TConstArrayView<FLoreStorageGetFileItem> InItems)
	: Items(InItems.GetData(), InItems.Num())
{
	RebuildNativeItems();
}

FLoreStorageGetFileItemArray::FLoreStorageGetFileItemArray(
	const FLoreStorageGetFileItemArray& Other)
	: Items(Other.Items)
{
	RebuildNativeItems();
}

FLoreStorageGetFileItemArray::FLoreStorageGetFileItemArray(FLoreStorageGetFileItemArray&& Other)
	: Items(MoveTemp(Other.Items))
{
	Other.NativeItems.Reset();
	RebuildNativeItems();
}

FLoreStorageGetFileItemArray& FLoreStorageGetFileItemArray::operator=(
	const FLoreStorageGetFileItemArray& Other)
{
	if (this != &Other)
	{
		Items = Other.Items;
		RebuildNativeItems();
	}

	return *this;
}

FLoreStorageGetFileItemArray& FLoreStorageGetFileItemArray::operator=(
	FLoreStorageGetFileItemArray&& Other)
{
	if (this != &Other)
	{
		Items = MoveTemp(Other.Items);
		Other.NativeItems.Reset();
		RebuildNativeItems();
	}

	return *this;
}

void FLoreStorageGetFileItemArray::RebuildNativeItems()
{
	NativeItems.Reset(Items.Num());
	for (const FLoreStorageGetFileItem& Item : Items)
	{
		NativeItems.Add(Item);
	}
}

FLoreStorageGetFileItemArray::operator lore_storage_get_file_item_array_t() const&
{
	if (NativeItems.IsEmpty())
	{
		return lore_storage_get_file_item_array_t{ nullptr, 0 };
	}

	return lore_storage_get_file_item_array_t{ NativeItems.GetData(),
											   StaticCast<uintptr_t>(NativeItems.Num()) };
}

FLoreStoragePutFileResolvedItem& FLoreStoragePutFileResolvedItem::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreStoragePutFileResolvedItem::operator lore_storage_put_file_resolved_item_t() const&
{
	lore_storage_put_file_resolved_item_t OutItem = Item;

	OutItem.path = Path;

	return OutItem;
}

FLoreStoragePutFileResolvedItemArray::FLoreStoragePutFileResolvedItemArray(
	TConstArrayView<FLoreStoragePutFileResolvedItem> InItems)
	: Items(InItems.GetData(), InItems.Num())
{
	RebuildNativeItems();
}

FLoreStoragePutFileResolvedItemArray::FLoreStoragePutFileResolvedItemArray(
	const FLoreStoragePutFileResolvedItemArray& Other)
	: Items(Other.Items)
{
	RebuildNativeItems();
}

FLoreStoragePutFileResolvedItemArray::FLoreStoragePutFileResolvedItemArray(
	FLoreStoragePutFileResolvedItemArray&& Other)
	: Items(MoveTemp(Other.Items))
{
	Other.NativeItems.Reset();
	RebuildNativeItems();
}

FLoreStoragePutFileResolvedItemArray& FLoreStoragePutFileResolvedItemArray::operator=(
	const FLoreStoragePutFileResolvedItemArray& Other)
{
	if (this != &Other)
	{
		Items = Other.Items;
		RebuildNativeItems();
	}

	return *this;
}

FLoreStoragePutFileResolvedItemArray& FLoreStoragePutFileResolvedItemArray::operator=(
	FLoreStoragePutFileResolvedItemArray&& Other)
{
	if (this != &Other)
	{
		Items = MoveTemp(Other.Items);
		Other.NativeItems.Reset();
		RebuildNativeItems();
	}

	return *this;
}

void FLoreStoragePutFileResolvedItemArray::RebuildNativeItems()
{
	NativeItems.Reset(Items.Num());
	for (const FLoreStoragePutFileResolvedItem& Item : Items)
	{
		NativeItems.Add(Item);
	}
}

FLoreStoragePutFileResolvedItemArray::operator lore_storage_put_file_resolved_item_array_t() const&
{
	if (NativeItems.IsEmpty())
	{
		return lore_storage_put_file_resolved_item_array_t{ nullptr, 0 };
	}

	return lore_storage_put_file_resolved_item_array_t{
		NativeItems.GetData(), StaticCast<uintptr_t>(NativeItems.Num())
	};
}

FLoreStorageGetFileResolvedItem& FLoreStorageGetFileResolvedItem::SetPath(FStringView InPath) &
{
	Path = FLoreString(InPath);

	return *this;
}

FLoreStorageGetFileResolvedItem::operator lore_storage_get_file_resolved_item_t() const&
{
	lore_storage_get_file_resolved_item_t OutItem = Item;

	OutItem.path = Path;

	return OutItem;
}

FLoreStorageGetFileResolvedItemArray::FLoreStorageGetFileResolvedItemArray(
	TConstArrayView<FLoreStorageGetFileResolvedItem> InItems)
	: Items(InItems.GetData(), InItems.Num())
{
	RebuildNativeItems();
}

FLoreStorageGetFileResolvedItemArray::FLoreStorageGetFileResolvedItemArray(
	const FLoreStorageGetFileResolvedItemArray& Other)
	: Items(Other.Items)
{
	RebuildNativeItems();
}

FLoreStorageGetFileResolvedItemArray::FLoreStorageGetFileResolvedItemArray(
	FLoreStorageGetFileResolvedItemArray&& Other)
	: Items(MoveTemp(Other.Items))
{
	Other.NativeItems.Reset();
	RebuildNativeItems();
}

FLoreStorageGetFileResolvedItemArray& FLoreStorageGetFileResolvedItemArray::operator=(
	const FLoreStorageGetFileResolvedItemArray& Other)
{
	if (this != &Other)
	{
		Items = Other.Items;
		RebuildNativeItems();
	}

	return *this;
}

FLoreStorageGetFileResolvedItemArray& FLoreStorageGetFileResolvedItemArray::operator=(
	FLoreStorageGetFileResolvedItemArray&& Other)
{
	if (this != &Other)
	{
		Items = MoveTemp(Other.Items);
		Other.NativeItems.Reset();
		RebuildNativeItems();
	}

	return *this;
}

void FLoreStorageGetFileResolvedItemArray::RebuildNativeItems()
{
	NativeItems.Reset(Items.Num());
	for (const FLoreStorageGetFileResolvedItem& Item : Items)
	{
		NativeItems.Add(Item);
	}
}

FLoreStorageGetFileResolvedItemArray::operator lore_storage_get_file_resolved_item_array_t() const&
{
	if (NativeItems.IsEmpty())
	{
		return lore_storage_get_file_resolved_item_array_t{ nullptr, 0 };
	}

	return lore_storage_get_file_resolved_item_array_t{
		NativeItems.GetData(), StaticCast<uintptr_t>(NativeItems.Num())
	};
}

FLoreStorageUploadItemArray::FLoreStorageUploadItemArray(
	TConstArrayView<FLoreStorageUploadItem> InItems)
	: Items(InItems.GetData(), InItems.Num())
{
}

FLoreStorageUploadItemArray::operator lore_storage_upload_item_array_t() const&
{
	// The item's only member is the native struct, so the elements already are native items.
	static_assert(sizeof(FLoreStorageUploadItem) == sizeof(lore_storage_upload_item_t),
		"FLoreStorageUploadItem must stay layout-compatible with its native item.");

	if (Items.IsEmpty())
	{
		return lore_storage_upload_item_array_t{ nullptr, 0 };
	}

	return lore_storage_upload_item_array_t{
		reinterpret_cast<const lore_storage_upload_item_t*>(Items.GetData()),
		StaticCast<uintptr_t>(Items.Num()) };
}
