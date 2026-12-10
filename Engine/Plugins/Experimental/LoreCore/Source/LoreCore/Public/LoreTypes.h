// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// lore.h carries no linkage guard of its own, so every include site must supply one.
extern "C" {
#include "lore.h"
}

/**
 * A borrowed, read-only view over a lore_binary_t.
 *
 * The View suffix carries this module's lifetime rule: valid for exactly as long as the callback
 * that produced it. Escaping that lifetime is explicit and visible at the call site -- ToArray().
 */
class FLoreBinaryView
{
public:
	constexpr FLoreBinaryView() = default;

	constexpr explicit FLoreBinaryView(const lore_binary_t& InBinary)
		: Data(InBinary)
	{
	}

	bool IsEmpty() const { return Data.payload == nullptr || Data.length == 0; }

	/** Answers zero for the degenerate null-pointer-with-a-length shape. */
	int32 NumBytes() const { return IsEmpty() ? 0 : IntCastChecked<int32>(Data.length); }

	/** Copies the borrowed bytes into an owned array. Used to escape the callback. */
	LORECORE_API TArray<uint8> ToArray() const;

private:
	lore_binary_t Data{ nullptr, 0 };
};

/**
 * A borrowed, read-only view over a lore_bytes_t.
 *
 * The View suffix carries this module's lifetime rule: valid for exactly as long as the callback
 * that produced it. Escaping that lifetime is explicit and visible at the call site -- ToArray().
 */
class FLoreBytesView
{
public:
	constexpr FLoreBytesView() = default;

	constexpr explicit FLoreBytesView(const lore_bytes_t& InBytes)
		: Data(InBytes)
	{
	}

	bool IsEmpty() const { return Data.ptr == nullptr || Data.len == 0; }

	/** Answers zero for the degenerate null-pointer-with-a-length shape. */
	int32 NumBytes() const { return IsEmpty() ? 0 : IntCastChecked<int32>(Data.len); }

	/** Borrows the bytes without copying. Same lifetime as this view; ToArray() escapes the callback. */
	TConstArrayView<uint8> GetDataView() const
	{
		return TConstArrayView<uint8>(StaticCast<const uint8*>(Data.ptr), NumBytes());
	}

	/** Copies the borrowed bytes into an owned array. Used to escape the callback. */
	LORECORE_API TArray<uint8> ToArray() const;

private:
	lore_bytes_t Data{ nullptr, 0 };
};

/**
 * A borrowed, read-only view over a lore_uint8_array_t, reading Lore's per-element uint8 flags as
 * bools.
 *
 * The View suffix carries this module's lifetime rule: valid for exactly as long as the callback
 * that produced it. Escaping that lifetime is explicit and visible at the call site -- ToArray().
 */
class FLoreUint8ArrayView
{
public:
	/** Yields bool by value; the elements are flag bytes, so there is no bool to reference. */
	class FIterator
	{
	public:
		constexpr explicit FIterator(const uint8* InElement)
			: Element(InElement)
		{
		}

		bool operator*() const { return *Element != 0; }

		FIterator& operator++()
		{
			++Element;
			return *this;
		}

		bool operator==(const FIterator& Other) const { return Element == Other.Element; }
		bool operator!=(const FIterator& Other) const { return Element != Other.Element; }

	private:
		const uint8* Element;
	};

	constexpr FLoreUint8ArrayView() = default;

	constexpr explicit FLoreUint8ArrayView(const lore_uint8_array_t& InArray)
		: Data(InArray)
	{
	}

	bool IsEmpty() const { return Data.ptr == nullptr || Data.count == 0; }

	/**
	 * Answers zero for the degenerate null-pointer-with-a-count shape. The count drives pointer
	 * arithmetic here, so it has to agree with IsEmpty() rather than be checked at every use.
	 */
	int32 Num() const { return IsEmpty() ? 0 : IntCastChecked<int32>(Data.count); }

	bool operator[](int32 Index) const
	{
		check(Index >= 0 && Index < Num());

		return Data.ptr[Index] != 0;
	}

	FIterator begin() const { return FIterator(IsEmpty() ? nullptr : Data.ptr); }
	FIterator end()   const { return FIterator(IsEmpty() ? nullptr : Data.ptr + Num()); }

	/** Reads every flag into an owned array of bools. Used to escape the callback. */
	LORECORE_API TArray<bool> ToArray() const;

private:
	lore_uint8_array_t Data{ nullptr, 0 };
};

/**
 * An owning array of metadata value formats, one per key, for the arguments that carry them.
 *
 * lore_metadata_type_t has no zero value, so a default-constructed instance converts to an empty
 * array rather than to a run of elements whose type was never chosen.
 */
class FLoreMetadataTypeArray
{
public:
	FLoreMetadataTypeArray() = default;
	LORECORE_API explicit FLoreMetadataTypeArray(TConstArrayView<lore_metadata_type_t> InTypes);

	/** Points into this object's elements, so it is only valid while the object is. */
	LORECORE_API operator lore_metadata_type_array_t() const&;
	operator lore_metadata_type_array_t() const&& = delete;

	int32 Num() const { return Data.Num(); }

private:
	TArray<lore_metadata_type_t> Data;
};

/**
 * A borrowed, read-only view over a lore_string_t.
 *
 * The View suffix carries this module's lifetime rule: valid for exactly as long as the callback
 * that produced it. Escaping that lifetime is explicit and visible at the call site -- ToString().
 */
class FLoreStringView
{
public:
	constexpr FLoreStringView() = default;

	constexpr explicit FLoreStringView(const lore_string_t& InString)
		: Data(InString)
	{
	}

	bool  IsEmpty()  const { return Data.string == nullptr || Data.length == 0; }
	int32 NumBytes() const { return IntCastChecked<int32>(Data.length); }

	/** Transcodes the borrowed UTF-8 into an owned FString. Used to escape the callback. */
	LORECORE_API FString ToString() const;

	/** Transcodes the borrowed UTF-8 into the caller's builder. Copies out; the borrow does not escape. */
	LORECORE_API static void AppendTo(FStringBuilderBase& OutBuilder, FLoreStringView InString);

private:
	lore_string_t Data{ nullptr, 0 };
};

class FLoreString
{
public:
	FLoreString() = default;

	/** Encodes to UTF-8 up front; this object owns the bytes from here on. */
	LORECORE_API explicit FLoreString(FStringView InString);

	LORECORE_API FLoreString(const FLoreString& Other);
	LORECORE_API FLoreString(FLoreString&& Other);
	LORECORE_API FLoreString& operator=(const FLoreString& Other);
	LORECORE_API FLoreString& operator=(FLoreString&& Other);

	LORECORE_API ~FLoreString();

	/**
	 * The span points into bytes this object owns, so it is only valid while the object is.
	 *
	 * Ref-qualified, and the rvalue overload deleted, so a conversion on a temporary is a
	 * compile error.
	 */
	operator lore_string_t() const&  { return Data; }
	operator lore_string_t() const&& = delete;

	bool  IsEmpty()  const { return Data.string == nullptr && Data.length == 0; }
	int32 NumBytes() const { return IntCastChecked<int32>(Data.length); }

private:
	lore_string_t Data{ nullptr, 0 };
};

/**
 * A borrowed, read-only view over a lore_string_array_t.
 *
 * Same lifetime rule as FLoreStringView, and it extends to the elements: indexing or iterating
 * hands back FLoreStringViews into the very same buffer, so they die with it. Escaping that
 * lifetime is ToString() per element, or ToArray() for the lot.
 */
class FLoreStringArrayView
{
public:
	/** Yields FLoreStringView by value; there is no element object to hand back a reference to. */
	class FIterator
	{
	public:
		constexpr explicit FIterator(const lore_string_t* InElement)
			: Element(InElement)
		{
		}

		FLoreStringView operator*() const { return FLoreStringView(*Element); }

		FIterator& operator++()
		{
			++Element;
			return *this;
		}

		bool operator==(const FIterator& Other) const { return Element == Other.Element; }
		bool operator!=(const FIterator& Other) const { return Element != Other.Element; }

	private:
		const lore_string_t* Element;
	};

	constexpr FLoreStringArrayView() = default;

	constexpr explicit FLoreStringArrayView(const lore_string_array_t& InArray)
		: Data(InArray)
	{
	}

	bool IsEmpty() const { return Data.ptr == nullptr || Data.count == 0; }

	/**
	 * Answers zero for the degenerate null-pointer-with-a-count shape, unlike
	 * FLoreStringView::NumBytes which reports the length it was given. The count drives pointer
	 * arithmetic here, so it has to agree with IsEmpty() rather than be checked at every use.
	 */
	int32 Num() const { return IsEmpty() ? 0 : IntCastChecked<int32>(Data.count); }

	FLoreStringView operator[](int32 Index) const
	{
		check(Index >= 0 && Index < Num());

		return FLoreStringView(Data.ptr[Index]);
	}

	FIterator begin() const { return FIterator(IsEmpty() ? nullptr : Data.ptr); }
	FIterator end()   const { return FIterator(IsEmpty() ? nullptr : Data.ptr + Num()); }

	/** Transcodes every element into owned FStrings. Used to escape the callback. */
	LORECORE_API TArray<FString> ToArray() const;

private:
	lore_string_array_t Data{ nullptr, 0 };
};

class FLoreStringArray
{
public:
	FLoreStringArray() = default;
	LORECORE_API explicit FLoreStringArray(TConstArrayView<FString> InStrings);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_string_array_t() const&;
	operator lore_string_array_t() const&& = delete;

	int32 Num() const { return Data.Num(); }

private:
	TArray<FLoreString> Data;
};

/**
 * An owning array of counts, for the arguments that flatten a nested list into one flat array plus
 * the number of its elements belonging to each entry.
 */
class FLoreUint32Array
{
public:
	FLoreUint32Array() = default;

	explicit FLoreUint32Array(TConstArrayView<uint32> InCounts)
		: Data(InCounts.GetData(), InCounts.Num())
	{
	}

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	operator lore_uint32_array_t() const&
	{
		return Data.IsEmpty()
			? lore_uint32_array_t{ nullptr, 0 }
			: lore_uint32_array_t{ Data.GetData(), StaticCast<uintptr_t>(Data.Num()) };
	}
	operator lore_uint32_array_t() const&& = delete;

	int32 Num() const { return Data.Num(); }

private:
	TArray<uint32> Data;
};

namespace LoreCore::Private
{
	/** Lowercase hex, two digits per byte, no separators. */
	LORECORE_API FString BytesToHexLower(TConstArrayView<uint8> Bytes);

	/** Fills OutBytes from exactly 2*OutBytes.Num() hex digits. Leaves it untouched on failure. */
	LORECORE_API bool HexToBytes(FStringView Hex, TArrayView<uint8> OutBytes);

	/**
	 * Reports an identifier that could not be built from what the caller supplied.
	 */
	LORECORE_API void ReportInvalidIdHex(FStringView Hex, int32 ExpectedNumBytes);
	LORECORE_API void ReportInvalidIdBytes(int32 SuppliedNumBytes, int32 ExpectedNumBytes);
}

/**
 * A fixed-size Lore identifier: a content hash, a context, or a partition.
 *
 * Unlike FLoreString these are self-contained PODs with no interior pointer, so a copy
 * already is a deep copy.
 */
template <typename DataType>
class TLoreId
{
public:
	static constexpr int32 NumBytes = static_cast<int32>(sizeof(DataType::data));

	/** All zero. */
	TLoreId() = default;

	/**
	 * Builds from hex: exactly 2 * NumBytes digits, upper or lower case.
	 */
	explicit TLoreId(FStringView InHex)
	{
		if (!FromHex(InHex, *this))
		{
			LoreCore::Private::ReportInvalidIdHex(InHex, NumBytes);
		}
	}

	/**
	 * Copies exactly NumBytes. Any other length is reported the same way and leaves this zero.
	 */
	explicit TLoreId(TConstArrayView<uint8> InBytes)
	{
		if (InBytes.Num() != NumBytes)
		{
			LoreCore::Private::ReportInvalidIdBytes(InBytes.Num(), NumBytes);
			return;
		}

		FMemory::Memcpy(Data.data, InBytes.GetData(), StaticCast<SIZE_T>(NumBytes));
	}

	operator DataType() const { return Data; }

	TConstArrayView<uint8> GetBytes() const { return TConstArrayView<uint8>(Data.data, NumBytes); }

	bool IsZero() const
	{
		for (int32 Index = 0; Index < NumBytes; ++Index)
		{
			if (Data.data[Index] != 0)
			{
				return false;
			}
		}

		return true;
	}

	/** Byte-wise equality. */
	friend bool operator==(const TLoreId& A, const TLoreId& B)
	{
		return FMemory::Memcmp(A.Data.data, B.Data.data, StaticCast<SIZE_T>(NumBytes)) == 0;
	}

	friend bool operator!=(const TLoreId& A, const TLoreId& B)
	{
		return !(A == B);
	}

	/** Lowercase hex, two digits per byte, no separators. */
	FString ToString() const
	{
		return LoreCore::Private::BytesToHexLower(GetBytes());
	}

	static bool FromHex(FStringView InHex, TLoreId& OutId)
	{
		DataType Parsed{};
		if (!LoreCore::Private::HexToBytes(InHex, TArrayView<uint8>(Parsed.data, NumBytes)))
		{
			return false;
		}

		OutId.Data = Parsed;
		return true;
	}

private:
	DataType Data{};
};

/** 32-byte content hash. */
using FLoreHash = TLoreId<lore_hash_t>;

/**
 * 16-byte context identifier.
 *
 * lore.h typedefs lore_branch_id_t onto lore_context_t, so FLoreBranchId names the same
 * type rather than a second one -- TLoreId<lore_branch_id_t> would be the very same
 * instantiation, not a sibling of it.
 */
using FLoreContext  = TLoreId<lore_context_t>;
using FLoreBranchId = FLoreContext;

/** 16-byte partition identifier; lore_repository_id_t is likewise a typedef of lore_partition_t. */
using FLorePartition    = TLoreId<lore_partition_t>;
using FLoreRepositoryId = FLorePartition;

/** 16-byte identifier of one local checkout of a repository. */
using FLoreInstanceId = TLoreId<lore_instance_id_t>;

/**
 * A borrowed, read-only view over a lore_instance_id_array_t.
 *
 * Same lifetime rule as the view it came from. The elements it yields are copies, so an
 * FLoreInstanceId taken from it outlives the callback.
 */
class FLoreInstanceIdArrayView
{
public:
	/** Yields FLoreInstanceId by value; there is no element object to hand back a reference to. */
	class FIterator
	{
	public:
		constexpr explicit FIterator(const lore_instance_id_t* InElement)
			: Element(InElement)
		{
		}

		FLoreInstanceId operator*() const
		{
			return FLoreInstanceId(TConstArrayView<uint8>(Element->data, FLoreInstanceId::NumBytes));
		}

		FIterator& operator++()
		{
			++Element;
			return *this;
		}

		bool operator==(const FIterator& Other) const { return Element == Other.Element; }
		bool operator!=(const FIterator& Other) const { return Element != Other.Element; }

	private:
		const lore_instance_id_t* Element;
	};

	constexpr FLoreInstanceIdArrayView() = default;

	constexpr explicit FLoreInstanceIdArrayView(const lore_instance_id_array_t& InArray)
		: Data(InArray)
	{
	}

	bool IsEmpty() const { return Data.ptr == nullptr || Data.count == 0; }

	/**
	 * Answers zero for the degenerate null-pointer-with-a-count shape. The count drives pointer
	 * arithmetic here, so it has to agree with IsEmpty() rather than be checked at every use.
	 */
	int32 Num() const { return IsEmpty() ? 0 : IntCastChecked<int32>(Data.count); }

	FLoreInstanceId operator[](int32 Index) const
	{
		check(Index >= 0 && Index < Num());

		return FLoreInstanceId(TConstArrayView<uint8>(Data.ptr[Index].data, FLoreInstanceId::NumBytes));
	}

	FIterator begin() const { return FIterator(IsEmpty() ? nullptr : Data.ptr); }
	FIterator end()   const { return FIterator(IsEmpty() ? nullptr : Data.ptr + Num()); }

private:
	lore_instance_id_array_t Data{ nullptr, 0 };
};

/**
 * The full address of a piece of content: a content hash together with the context it is stored
 * under, which is what lets the same content be addressed more than once.
 *
 * Self-contained, so a copy already is a deep copy and an address read inside a callback stays
 * valid after it returns.
 */
class FLoreAddress
{
public:
	/** All zero, in both halves. */
	FLoreAddress() = default;

	FLoreAddress(const FLoreHash& InHash, const FLoreContext& InContext)
		: Hash(InHash)
		, Context(InContext)
	{
	}

	explicit FLoreAddress(const lore_address_t& InAddress)
		: Hash(TConstArrayView<uint8>(InAddress.hash.data, FLoreHash::NumBytes))
		, Context(TConstArrayView<uint8>(InAddress.context.data, FLoreContext::NumBytes))
	{
	}

	operator lore_address_t() const { return lore_address_t{ Hash, Context }; }

	FLoreHash    GetHash()    const { return Hash; }
	FLoreContext GetContext() const { return Context; }

	bool IsZero() const { return Hash.IsZero() && Context.IsZero(); }

private:
	FLoreHash    Hash;
	FLoreContext Context;
};

/**
 * A borrowed, read-only view over a lore_metadata_t: one value, tagged by the kind it holds.
 *
 * lore_metadata_t is a tagged union, so reading a member that does not match the active tag is
 * undefined. Every getter is therefore guarded by the tag it belongs to and answers a default when
 * the tag says otherwise; GetType() is what tells a real value from that default.
 *
 * Lifetime: the fixed-size getters hand back owned values that outlive the view, while GetString()
 * and GetBinary() borrow, so keeping their contents past the callback means copying them out.
 */
class FLoreMetadataView
{
public:
	constexpr FLoreMetadataView() = default;

	constexpr explicit FLoreMetadataView(const lore_metadata_t& InValue)
		: Value(&InValue)
	{
	}

	constexpr explicit operator bool() const { return Value != nullptr; }

	/**
	 * The kind of value held.
	 *
	 * A falsy view answers a zero that is deliberately not one of the enumerators: the tag has no
	 * zero value, so nothing here can be mistaken for a type that was actually chosen.
	 */
	lore_metadata_type_t GetType() const
	{
		return Value
			? static_cast<lore_metadata_type_t>(Value->tag)
			: static_cast<lore_metadata_type_t>(0);
	}

	/** For a LORE_METADATA_TYPE_ADDRESS value. */
	FLoreAddress GetAddress() const
	{
		return GetType() == LORE_METADATA_TYPE_ADDRESS ? FLoreAddress(Value->address) : FLoreAddress();
	}

	/** For a LORE_METADATA_TYPE_BOOLEAN value, where Lore reads any non-zero byte as true. */
	bool GetBoolean() const
	{
		return GetType() == LORE_METADATA_TYPE_BOOLEAN && Value->boolean != 0;
	}

	/** For a LORE_METADATA_TYPE_CONTEXT value. */
	FLoreContext GetContext() const
	{
		return GetType() == LORE_METADATA_TYPE_CONTEXT
			? FLoreContext(TConstArrayView<uint8>(Value->context.data, FLoreContext::NumBytes))
			: FLoreContext();
	}

	/** For a LORE_METADATA_TYPE_HASH value. */
	FLoreHash GetHash() const
	{
		return GetType() == LORE_METADATA_TYPE_HASH
			? FLoreHash(TConstArrayView<uint8>(Value->hash.data, FLoreHash::NumBytes))
			: FLoreHash();
	}

	/** For a LORE_METADATA_TYPE_NUMERIC value. */
	uint64 GetNumeric() const
	{
		return GetType() == LORE_METADATA_TYPE_NUMERIC ? Value->numeric : 0ull;
	}

	/** For a LORE_METADATA_TYPE_STRING value, whose bytes are UTF-8 and not terminated. */
	FLoreStringView GetString() const
	{
		return GetType() == LORE_METADATA_TYPE_STRING ? FLoreStringView(Value->string) : FLoreStringView();
	}

	/** For a LORE_METADATA_TYPE_BINARY value, stored exactly as it was supplied. */
	FLoreBinaryView GetBinary() const
	{
		return GetType() == LORE_METADATA_TYPE_BINARY ? FLoreBinaryView(Value->binary) : FLoreBinaryView();
	}

private:
	const lore_metadata_t* Value = nullptr;
};

/**
 * A borrowed, read-only view over a lore_trace_location_t: one entry of an error's captured trace,
 * the source location where the error was created or forwarded.
 *
 * Lifetime: the same as the event it was read from. The strings borrow, so keeping them past the
 * callback means copying them out.
 */
class FLoreTraceLocationView
{
public:
	constexpr FLoreTraceLocationView() = default;

	constexpr explicit FLoreTraceLocationView(const lore_trace_location_t& InLocation)
		: Location(&InLocation)
	{
	}

	constexpr explicit operator bool() const { return Location != nullptr; }

	/** The source file path. */
	FLoreStringView GetFile() const
	{
		return Location ? FLoreStringView(Location->file) : FLoreStringView();
	}

	/** The line number in the source file. */
	uint32 GetLine() const { return Location ? Location->line : 0u; }

	/** The column number in the source file. */
	uint32 GetColumn() const { return Location ? Location->column : 0u; }

	/** What was being done at this location. Empty when the location has no context. */
	FLoreStringView GetContext() const
	{
		return Location ? FLoreStringView(Location->context) : FLoreStringView();
	}

private:
	const lore_trace_location_t* Location = nullptr;
};

/**
 * A borrowed, read-only view over a lore_trace_location_array_t.
 *
 * Same lifetime rule as FLoreTraceLocationView, and it extends to the elements: indexing or
 * iterating hands back FLoreTraceLocationViews into the very same buffer, so they die with it.
 */
class FLoreTraceLocationArrayView
{
public:
	/** Yields FLoreTraceLocationView by value; there is no element object to hand back a reference to. */
	class FIterator
	{
	public:
		constexpr explicit FIterator(const lore_trace_location_t* InElement)
			: Element(InElement)
		{
		}

		FLoreTraceLocationView operator*() const { return FLoreTraceLocationView(*Element); }

		FIterator& operator++()
		{
			++Element;
			return *this;
		}

		bool operator==(const FIterator& Other) const { return Element == Other.Element; }
		bool operator!=(const FIterator& Other) const { return Element != Other.Element; }

	private:
		const lore_trace_location_t* Element;
	};

	constexpr FLoreTraceLocationArrayView() = default;

	constexpr explicit FLoreTraceLocationArrayView(const lore_trace_location_array_t& InArray)
		: Data(InArray)
	{
	}

	bool IsEmpty() const { return Data.ptr == nullptr || Data.count == 0; }

	/**
	 * Answers zero for the degenerate null-pointer-with-a-count shape. The count drives pointer
	 * arithmetic here, so it has to agree with IsEmpty() rather than be checked at every use.
	 */
	int32 Num() const { return IsEmpty() ? 0 : IntCastChecked<int32>(Data.count); }

	FLoreTraceLocationView operator[](int32 Index) const
	{
		check(Index >= 0 && Index < Num());

		return FLoreTraceLocationView(Data.ptr[Index]);
	}

	FIterator begin() const { return FIterator(IsEmpty() ? nullptr : Data.ptr); }
	FIterator end()   const { return FIterator(IsEmpty() ? nullptr : Data.ptr + Num()); }

private:
	lore_trace_location_array_t Data{ nullptr, 0 };
};

/**
 * A borrowed, read-only view over a lore_error_detail_t: the error payload an event carries for a
 * failed operation, as its error code, its message, and the trace captured where it arose.
 *
 * Lifetime: the same as the event it was read from. The message and the trace borrow, so keeping
 * them past the callback means copying them out.
 */
class FLoreErrorDetailView
{
public:
	constexpr FLoreErrorDetailView() = default;

	constexpr explicit FLoreErrorDetailView(const lore_error_detail_t& InDetail)
		: Detail(&InDetail)
	{
	}

	constexpr explicit operator bool() const { return Detail != nullptr; }

	/**
	 * The error code: zero on success, -1 for an internal error, and otherwise a code from Lore's
	 * error registry.
	 *
	 * A falsy view answers MAX_int32 rather than 0, because 0 is the success code and would read as
	 * a verdict this view is in no position to give.
	 */
	int32 GetErrorCode() const { return Detail ? Detail->error_code : MAX_int32; }

	/** Lore's description of the failure, for logs. Empty on success and on a falsy view. */
	FLoreStringView GetMessage() const
	{
		return Detail ? FLoreStringView(Detail->message) : FLoreStringView();
	}

	/**
	 * Where the error arose, one entry per trace location. Empty when Lore was built without
	 * location tracking, when the error carries no trace, and on a falsy view.
	 */
	FLoreTraceLocationArrayView GetTraceLocations() const
	{
		return Detail
			? FLoreTraceLocationArrayView(Detail->trace_locations)
			: FLoreTraceLocationArrayView();
	}

private:
	const lore_error_detail_t* Detail = nullptr;
};

/**
 * An open content-addressed store, held as the registry key Lore issued for it.
 *
 * The handle id arrives on a LORE_EVENT_STORAGE_OPENED event.
 */
class FLoreStore
{
public:
	/** The reserved invalid handle. */
	FLoreStore() = default;

	constexpr explicit FLoreStore(uint64 InHandleId)
		: HandleId(InHandleId)
	{
	}

	constexpr uint64 GetHandleId() const { return HandleId; }

	/** Zero is the reserved invalid key, so any other one names a registered store. */
	constexpr bool IsValid() const { return HandleId != 0; }

	constexpr operator lore_store_t() const { return lore_store_t{ HandleId }; }

private:
	uint64 HandleId = 0;
};

/**
 * An open in-memory revision tree, held as the registry key Lore issued for it.
 *
 * Opaque by contract: the key is not a pointer and must not be cast to or from one.
 */
class FLoreRevisionTree
{
public:
	/** The reserved invalid handle. */
	FLoreRevisionTree() = default;

	constexpr explicit FLoreRevisionTree(uint64 InHandleId)
		: HandleId(InHandleId)
	{
	}

	constexpr uint64 GetHandleId() const { return HandleId; }

	/** Zero is the reserved invalid key, so any other one names a loaded tree. */
	constexpr bool IsValid() const { return HandleId != 0; }

	constexpr operator lore_revision_tree_t() const { return lore_revision_tree_t{ HandleId }; }

private:
	uint64 HandleId = 0;
};

/**
 * An owning metadata value, tagged by the kind it holds.
 *
 * The verbs that record metadata take a lore_metadata_t by value, and the string and binary kinds
 * are spans, so their bytes have to outlive the call. This object holds them and rebuilds the span
 * on each conversion instead of caching it, which is what keeps a copy of it correct.
 */
class FLoreMetadata
{
public:
	/** A zeroed value, whose tag is deliberately not one of the enumerators. */
	FLoreMetadata() = default;

	/** A LORE_METADATA_TYPE_ADDRESS value. */
	static LORECORE_API FLoreMetadata MakeAddress(const FLoreAddress& InValue);

	/** A LORE_METADATA_TYPE_BOOLEAN value, which Lore stores as one byte. */
	static LORECORE_API FLoreMetadata MakeBoolean(bool bInValue);

	/** A LORE_METADATA_TYPE_CONTEXT value. */
	static LORECORE_API FLoreMetadata MakeContext(const FLoreContext& InValue);

	/** A LORE_METADATA_TYPE_HASH value. */
	static LORECORE_API FLoreMetadata MakeHash(const FLoreHash& InValue);

	/** A LORE_METADATA_TYPE_NUMERIC value. */
	static LORECORE_API FLoreMetadata MakeNumeric(uint64 InValue);

	/** A LORE_METADATA_TYPE_STRING value, encoded to UTF-8 up front and not terminated. */
	static LORECORE_API FLoreMetadata MakeString(FStringView InValue);

	/** A LORE_METADATA_TYPE_BINARY value, copied and stored exactly as supplied. */
	static LORECORE_API FLoreMetadata MakeBinary(TConstArrayView<uint8> InValue);

	/**
	 * The string and binary kinds convert to a span into bytes this object owns, so the result is
	 * ref-qualified for the same reason FLoreString's is.
	 */
	LORECORE_API operator lore_metadata_t() const&;
	operator lore_metadata_t() const&& = delete;

private:
	lore_metadata_t Value{};

	FLoreString   String;
	TArray<uint8> Binary;
};

/**
 * One node to add to a revision tree: where it hangs, what it is called, and what it points at.
 *
 * Write-only, chaining setters. The parent is the node SetParentNodeId names, or, when that is left
 * at the invalid-node sentinel, the node the batch entry at SetParentEntryIndex creates.
 */
class FLoreRevisionTreeAddEntry
{
public:
	FLoreRevisionTreeAddEntry() = default;

	/** Caller-chosen id echoed back on this entry's completion event. */
	FLoreRevisionTreeAddEntry& SetEntryId(uint64 InEntryId) &
	{
		Entry.entry_id = InEntryId;
		return *this;
	}

	/** Existing parent for the new node. */
	FLoreRevisionTreeAddEntry& SetParentNodeId(lore_node_id_t InParentNodeId) &
	{
		Entry.parent_node_id = InParentNodeId;
		return *this;
	}

	/** Index of the earlier entry in this batch whose new node is the parent. */
	FLoreRevisionTreeAddEntry& SetParentEntryIndex(uint32 InParentEntryIndex) &
	{
		Entry.parent_entry_index = InParentEntryIndex;
		return *this;
	}

	/** Name of the new child within its parent. */
	LORECORE_API FLoreRevisionTreeAddEntry& SetName(FStringView InName) &;

	/** Node type: 0 directory, 1 file, 2 link. */
	FLoreRevisionTreeAddEntry& SetKind(uint32 InKind) &
	{
		Entry.kind = InKind;
		return *this;
	}

	/** POSIX permission bits. */
	FLoreRevisionTreeAddEntry& SetMode(uint16 InMode) &
	{
		Entry.mode = InMode;
		return *this;
	}

	/** Content size in bytes; zero for a directory. */
	FLoreRevisionTreeAddEntry& SetSize(uint64 InSize) &
	{
		Entry.size = InSize;
		return *this;
	}

	/** Content address of the new node. */
	FLoreRevisionTreeAddEntry& SetAddress(const FLoreAddress& InAddress) &
	{
		Entry.address = InAddress;
		return *this;
	}

	/** The name converts to a span into bytes this object owns, so it is ref-qualified. */
	LORECORE_API operator lore_revision_tree_add_entry_t() const&;
	operator lore_revision_tree_add_entry_t() const&& = delete;

private:
	lore_revision_tree_add_entry_t Entry{};

	FLoreString Name;
};

/**
 * An owning array of FLoreRevisionTreeAddEntry, flattened into the native entries the add verb
 * takes.
 *
 * Lifetime: the flattened entries carry spans into the entry copies this object keeps, so the
 * converted array is valid for exactly as long as the object is. Copying or moving the object
 * reflattens them, because spans left pointing into the object they came from would dangle.
 */
class FLoreRevisionTreeAddEntryArray
{
public:
	FLoreRevisionTreeAddEntryArray() = default;
	LORECORE_API explicit FLoreRevisionTreeAddEntryArray(
		TConstArrayView<FLoreRevisionTreeAddEntry> InEntries);

	LORECORE_API FLoreRevisionTreeAddEntryArray(const FLoreRevisionTreeAddEntryArray& Other);
	LORECORE_API FLoreRevisionTreeAddEntryArray(FLoreRevisionTreeAddEntryArray&& Other);
	LORECORE_API FLoreRevisionTreeAddEntryArray& operator=(
		const FLoreRevisionTreeAddEntryArray& Other);
	LORECORE_API FLoreRevisionTreeAddEntryArray& operator=(FLoreRevisionTreeAddEntryArray&& Other);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_revision_tree_add_entry_array_t() const&;
	operator lore_revision_tree_add_entry_array_t() const&& = delete;

	int32 Num() const { return Entries.Num(); }

private:
	/** Converts every element of Entries afresh, which is what aims the spans at those elements. */
	void RebuildNativeEntries();

	TArray<FLoreRevisionTreeAddEntry>      Entries;
	TArray<lore_revision_tree_add_entry_t> NativeEntries;
};

/**
 * One subtree to remove from a revision tree, named by its root, which must exist and must not be
 * the tree root itself.
 *
 * Write-only, chaining setters. Self-contained, so a copy already is a deep copy.
 */
class FLoreRevisionTreeDeleteEntry
{
public:
	FLoreRevisionTreeDeleteEntry() = default;

	/** Caller-chosen id echoed back on this entry's completion event. */
	FLoreRevisionTreeDeleteEntry& SetEntryId(uint64 InEntryId) &
	{
		Entry.entry_id = InEntryId;
		return *this;
	}

	/** Root of the subtree to remove, transitive children included. */
	FLoreRevisionTreeDeleteEntry& SetNodeId(lore_node_id_t InNodeId) &
	{
		Entry.node_id = InNodeId;
		return *this;
	}

	operator lore_revision_tree_delete_entry_t() const { return Entry; }

private:
	lore_revision_tree_delete_entry_t Entry{};
};

/**
 * An owning array of FLoreRevisionTreeDeleteEntry.
 *
 * Lifetime: the converted array points into this object's elements, so it is valid for exactly as
 * long as the object is.
 */
class FLoreRevisionTreeDeleteEntryArray
{
public:
	FLoreRevisionTreeDeleteEntryArray() = default;
	LORECORE_API explicit FLoreRevisionTreeDeleteEntryArray(
		TConstArrayView<FLoreRevisionTreeDeleteEntry> InEntries);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_revision_tree_delete_entry_array_t() const&;
	operator lore_revision_tree_delete_entry_array_t() const&& = delete;

	int32 Num() const { return Entries.Num(); }

private:
	TArray<FLoreRevisionTreeDeleteEntry> Entries;
};

/**
 * One leaf node to rewrite in a revision tree: new permissions, new size, new content address.
 *
 * Write-only, chaining setters. Self-contained, so a copy already is a deep copy.
 */
class FLoreRevisionTreeModifyEntry
{
public:
	FLoreRevisionTreeModifyEntry() = default;

	/** Caller-chosen id echoed back on this entry's completion event. */
	FLoreRevisionTreeModifyEntry& SetEntryId(uint64 InEntryId) &
	{
		Entry.entry_id = InEntryId;
		return *this;
	}

	/** Leaf node to rewrite; Lore rejects a non-leaf target. */
	FLoreRevisionTreeModifyEntry& SetNodeId(lore_node_id_t InNodeId) &
	{
		Entry.node_id = InNodeId;
		return *this;
	}

	/** New POSIX permission bits. */
	FLoreRevisionTreeModifyEntry& SetMode(uint16 InMode) &
	{
		Entry.mode = InMode;
		return *this;
	}

	/** New content size in bytes. */
	FLoreRevisionTreeModifyEntry& SetSize(uint64 InSize) &
	{
		Entry.size = InSize;
		return *this;
	}

	/** New content address; a zero context preserves the node's file id. */
	FLoreRevisionTreeModifyEntry& SetAddress(const FLoreAddress& InAddress) &
	{
		Entry.address = InAddress;
		return *this;
	}

	operator lore_revision_tree_modify_entry_t() const { return Entry; }

private:
	lore_revision_tree_modify_entry_t Entry{};
};

/**
 * An owning array of FLoreRevisionTreeModifyEntry.
 *
 * Lifetime: the converted array points into this object's elements, so it is valid for exactly as
 * long as the object is.
 */
class FLoreRevisionTreeModifyEntryArray
{
public:
	FLoreRevisionTreeModifyEntryArray() = default;
	LORECORE_API explicit FLoreRevisionTreeModifyEntryArray(
		TConstArrayView<FLoreRevisionTreeModifyEntry> InEntries);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_revision_tree_modify_entry_array_t() const&;
	operator lore_revision_tree_modify_entry_array_t() const&& = delete;

	int32 Num() const { return Entries.Num(); }

private:
	TArray<FLoreRevisionTreeModifyEntry> Entries;
};

/**
 * One node to move within a revision tree: the node, the parent it lands under, and the name it
 * takes there. Naming its current parent renames it in place.
 *
 * Write-only, chaining setters. The node's file id survives the move.
 */
class FLoreRevisionTreeMoveEntry
{
public:
	FLoreRevisionTreeMoveEntry() = default;

	/** Caller-chosen id echoed back on this entry's completion event. */
	FLoreRevisionTreeMoveEntry& SetEntryId(uint64 InEntryId) &
	{
		Entry.entry_id = InEntryId;
		return *this;
	}

	/** Node to move; it must exist and must not be the tree root. */
	FLoreRevisionTreeMoveEntry& SetNodeId(lore_node_id_t InNodeId) &
	{
		Entry.node_id = InNodeId;
		return *this;
	}

	/** Parent the node is reparented under. */
	FLoreRevisionTreeMoveEntry& SetDestinationParentId(lore_node_id_t InDestinationParentId) &
	{
		Entry.destination_parent_id = InDestinationParentId;
		return *this;
	}

	/** Name the node takes at the destination. */
	LORECORE_API FLoreRevisionTreeMoveEntry& SetDestinationName(FStringView InDestinationName) &;

	/** The destination name converts to a span into bytes this object owns, so it is ref-qualified. */
	LORECORE_API operator lore_revision_tree_move_entry_t() const&;
	operator lore_revision_tree_move_entry_t() const&& = delete;

private:
	lore_revision_tree_move_entry_t Entry{};

	FLoreString DestinationName;
};

/**
 * An owning array of FLoreRevisionTreeMoveEntry, flattened into the native entries the move verb
 * takes.
 *
 * Lifetime: the flattened entries carry spans into the entry copies this object keeps, so the
 * converted array is valid for exactly as long as the object is. Copying or moving the object
 * reflattens them, because spans left pointing into the object they came from would dangle.
 */
class FLoreRevisionTreeMoveEntryArray
{
public:
	FLoreRevisionTreeMoveEntryArray() = default;
	LORECORE_API explicit FLoreRevisionTreeMoveEntryArray(
		TConstArrayView<FLoreRevisionTreeMoveEntry> InEntries);

	LORECORE_API FLoreRevisionTreeMoveEntryArray(const FLoreRevisionTreeMoveEntryArray& Other);
	LORECORE_API FLoreRevisionTreeMoveEntryArray(FLoreRevisionTreeMoveEntryArray&& Other);
	LORECORE_API FLoreRevisionTreeMoveEntryArray& operator=(
		const FLoreRevisionTreeMoveEntryArray& Other);
	LORECORE_API FLoreRevisionTreeMoveEntryArray& operator=(
		FLoreRevisionTreeMoveEntryArray&& Other);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_revision_tree_move_entry_array_t() const&;
	operator lore_revision_tree_move_entry_array_t() const&& = delete;

	int32 Num() const { return Entries.Num(); }

private:
	/** Converts every element of Entries afresh, which is what aims the spans at those elements. */
	void RebuildNativeEntries();

	TArray<FLoreRevisionTreeMoveEntry>      Entries;
	TArray<lore_revision_tree_move_entry_t> NativeEntries;
};

/**
 * One metadata pair to record on a revision tree.
 *
 * Write-only, chaining setters. The value carries its own kind, so there is no separate format tag,
 * and a later entry naming the same key overwrites this one.
 */
class FLoreRevisionTreeMetadataSetEntry
{
public:
	FLoreRevisionTreeMetadataSetEntry() = default;

	/** Caller-chosen id echoed back on this entry's completion event. */
	FLoreRevisionTreeMetadataSetEntry& SetEntryId(uint64 InEntryId) &
	{
		Entry.entry_id = InEntryId;
		return *this;
	}

	/** Key to record under. */
	LORECORE_API FLoreRevisionTreeMetadataSetEntry& SetKey(FStringView InKey) &;

	/** Value to store, under the kind it carries. */
	LORECORE_API FLoreRevisionTreeMetadataSetEntry& SetValue(const FLoreMetadata& InValue) &;

	/** The key and the value convert to spans into bytes this object owns, so it is ref-qualified. */
	LORECORE_API operator lore_revision_tree_metadata_set_entry_t() const&;
	operator lore_revision_tree_metadata_set_entry_t() const&& = delete;

private:
	lore_revision_tree_metadata_set_entry_t Entry{};

	FLoreString   Key;
	FLoreMetadata Value;
};

/**
 * An owning array of FLoreRevisionTreeMetadataSetEntry, flattened into the native entries the
 * metadata set verb takes.
 *
 * Lifetime: the flattened entries carry spans into the entry copies this object keeps, so the
 * converted array is valid for exactly as long as the object is. Copying or moving the object
 * reflattens them, because spans left pointing into the object they came from would dangle.
 */
class FLoreRevisionTreeMetadataSetEntryArray
{
public:
	FLoreRevisionTreeMetadataSetEntryArray() = default;
	LORECORE_API explicit FLoreRevisionTreeMetadataSetEntryArray(
		TConstArrayView<FLoreRevisionTreeMetadataSetEntry> InEntries);

	LORECORE_API FLoreRevisionTreeMetadataSetEntryArray(
		const FLoreRevisionTreeMetadataSetEntryArray& Other);
	LORECORE_API FLoreRevisionTreeMetadataSetEntryArray(
		FLoreRevisionTreeMetadataSetEntryArray&& Other);
	LORECORE_API FLoreRevisionTreeMetadataSetEntryArray& operator=(
		const FLoreRevisionTreeMetadataSetEntryArray& Other);
	LORECORE_API FLoreRevisionTreeMetadataSetEntryArray& operator=(
		FLoreRevisionTreeMetadataSetEntryArray&& Other);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_revision_tree_metadata_set_entry_array_t() const&;
	operator lore_revision_tree_metadata_set_entry_array_t() const&& = delete;

	int32 Num() const { return Entries.Num(); }

private:
	/** Converts every element of Entries afresh, which is what aims the spans at those elements. */
	void RebuildNativeEntries();

	TArray<FLoreRevisionTreeMetadataSetEntry>       Entries;
	TArray<lore_revision_tree_metadata_set_entry_t> NativeEntries;
};

/**
 * One metadata key to read from a revision tree.
 *
 * Write-only, chaining setters.
 */
class FLoreRevisionTreeMetadataGetEntry
{
public:
	FLoreRevisionTreeMetadataGetEntry() = default;

	/** Caller-chosen id echoed back on this entry's completion event. */
	FLoreRevisionTreeMetadataGetEntry& SetEntryId(uint64 InEntryId) &
	{
		Entry.entry_id = InEntryId;
		return *this;
	}

	/** Key to read. */
	LORECORE_API FLoreRevisionTreeMetadataGetEntry& SetKey(FStringView InKey) &;

	/** The key converts to a span into bytes this object owns, so it is ref-qualified. */
	LORECORE_API operator lore_revision_tree_metadata_get_entry_t() const&;
	operator lore_revision_tree_metadata_get_entry_t() const&& = delete;

private:
	lore_revision_tree_metadata_get_entry_t Entry{};

	FLoreString Key;
};

/**
 * An owning array of FLoreRevisionTreeMetadataGetEntry, flattened into the native entries the
 * metadata get verb takes.
 *
 * Lifetime: the flattened entries carry spans into the entry copies this object keeps, so the
 * converted array is valid for exactly as long as the object is. Copying or moving the object
 * reflattens them, because spans left pointing into the object they came from would dangle.
 */
class FLoreRevisionTreeMetadataGetEntryArray
{
public:
	FLoreRevisionTreeMetadataGetEntryArray() = default;
	LORECORE_API explicit FLoreRevisionTreeMetadataGetEntryArray(
		TConstArrayView<FLoreRevisionTreeMetadataGetEntry> InEntries);

	LORECORE_API FLoreRevisionTreeMetadataGetEntryArray(
		const FLoreRevisionTreeMetadataGetEntryArray& Other);
	LORECORE_API FLoreRevisionTreeMetadataGetEntryArray(
		FLoreRevisionTreeMetadataGetEntryArray&& Other);
	LORECORE_API FLoreRevisionTreeMetadataGetEntryArray& operator=(
		const FLoreRevisionTreeMetadataGetEntryArray& Other);
	LORECORE_API FLoreRevisionTreeMetadataGetEntryArray& operator=(
		FLoreRevisionTreeMetadataGetEntryArray&& Other);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_revision_tree_metadata_get_entry_array_t() const&;
	operator lore_revision_tree_metadata_get_entry_array_t() const&& = delete;

	int32 Num() const { return Entries.Num(); }

private:
	/** Converts every element of Entries afresh, which is what aims the spans at those elements. */
	void RebuildNativeEntries();

	TArray<FLoreRevisionTreeMetadataGetEntry>       Entries;
	TArray<lore_revision_tree_metadata_get_entry_t> NativeEntries;
};

/**
 * One metadata key to remove from a revision tree.
 *
 * Write-only, chaining setters. A key that is not set is a no-op.
 */
class FLoreRevisionTreeMetadataClearEntry
{
public:
	FLoreRevisionTreeMetadataClearEntry() = default;

	/** Caller-chosen id echoed back on this entry's completion event. */
	FLoreRevisionTreeMetadataClearEntry& SetEntryId(uint64 InEntryId) &
	{
		Entry.entry_id = InEntryId;
		return *this;
	}

	/** Key to remove. */
	LORECORE_API FLoreRevisionTreeMetadataClearEntry& SetKey(FStringView InKey) &;

	/** The key converts to a span into bytes this object owns, so it is ref-qualified. */
	LORECORE_API operator lore_revision_tree_metadata_clear_entry_t() const&;
	operator lore_revision_tree_metadata_clear_entry_t() const&& = delete;

private:
	lore_revision_tree_metadata_clear_entry_t Entry{};

	FLoreString Key;
};

/**
 * An owning array of FLoreRevisionTreeMetadataClearEntry, flattened into the native entries the
 * metadata clear verb takes.
 *
 * Lifetime: the flattened entries carry spans into the entry copies this object keeps, so the
 * converted array is valid for exactly as long as the object is. Copying or moving the object
 * reflattens them, because spans left pointing into the object they came from would dangle.
 */
class FLoreRevisionTreeMetadataClearEntryArray
{
public:
	FLoreRevisionTreeMetadataClearEntryArray() = default;
	LORECORE_API explicit FLoreRevisionTreeMetadataClearEntryArray(
		TConstArrayView<FLoreRevisionTreeMetadataClearEntry> InEntries);

	LORECORE_API FLoreRevisionTreeMetadataClearEntryArray(
		const FLoreRevisionTreeMetadataClearEntryArray& Other);
	LORECORE_API FLoreRevisionTreeMetadataClearEntryArray(
		FLoreRevisionTreeMetadataClearEntryArray&& Other);
	LORECORE_API FLoreRevisionTreeMetadataClearEntryArray& operator=(
		const FLoreRevisionTreeMetadataClearEntryArray& Other);
	LORECORE_API FLoreRevisionTreeMetadataClearEntryArray& operator=(
		FLoreRevisionTreeMetadataClearEntryArray&& Other);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_revision_tree_metadata_clear_entry_array_t() const&;
	operator lore_revision_tree_metadata_clear_entry_array_t() const&& = delete;

	int32 Num() const { return Entries.Num(); }

private:
	/** Converts every element of Entries afresh, which is what aims the spans at those elements. */
	void RebuildNativeEntries();

	TArray<FLoreRevisionTreeMetadataClearEntry>       Entries;
	TArray<lore_revision_tree_metadata_clear_entry_t> NativeEntries;
};

/**
 * One buffer to hash and store at a partition and context.
 *
 * Write-only, chaining setters.
 */
class FLoreStoragePutItem
{
public:
	FLoreStoragePutItem() = default;

	/** Caller-chosen id echoed back on this item's completion event. */
	FLoreStoragePutItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/** Target partition; the zero/default partition rejects with INVALID_ARGUMENTS. */
	FLoreStoragePutItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Dedup tag stored alongside the content hash in the resulting address. */
	FLoreStoragePutItem& SetContext(const FLoreContext& InContext) &
	{
		Item.context = InContext;
		return *this;
	}

	/** Bytes to hash and store; the item takes ownership of the buffer. */
	LORECORE_API FLoreStoragePutItem& SetData(TArray<uint8>&& InData) &;

	/** Opt into remote upload; honored on the remote path, ignored local-only. */
	FLoreStoragePutItem& SetRemoteWrite(bool bInRemoteWrite) &
	{
		Item.remote_write = StaticCast<uint8>(bInRemoteWrite);
		return *this;
	}

	/** Tag the fragment so future remote reads always cache it locally. */
	FLoreStoragePutItem& SetLocalCache(bool bInLocalCache) &
	{
		Item.local_cache = StaticCast<uint8>(bInLocalCache);
		return *this;
	}

	/** Leaf fragment size cap for large buffers; 0 lets the writer choose. */
	FLoreStoragePutItem& SetFixedSizeChunk(uint64 InFixedSizeChunk) &
	{
		Item.fixed_size_chunk = InFixedSizeChunk;
		return *this;
	}

	/** The data converts to a span into bytes this object owns, so it is ref-qualified. */
	LORECORE_API operator lore_storage_put_item_t() const&;
	operator lore_storage_put_item_t() const&& = delete;

private:
	lore_storage_put_item_t Item{};

	TArray<uint8> Data;
};

/**
 * An owning array of FLoreStoragePutItem, flattened into the native items the put verb takes.
 *
 * Lifetime: the flattened items carry spans into the item copies this object keeps, so the
 * converted array is valid for exactly as long as the object is. Copying or moving the object
 * reflattens them, because spans left pointing into the object they came from would dangle.
 */
class FLoreStoragePutItemArray
{
public:
	FLoreStoragePutItemArray() = default;
	LORECORE_API explicit FLoreStoragePutItemArray(TArray<FLoreStoragePutItem>&& InItems);

	LORECORE_API FLoreStoragePutItemArray(const FLoreStoragePutItemArray& Other);
	LORECORE_API FLoreStoragePutItemArray(FLoreStoragePutItemArray&& Other);
	LORECORE_API FLoreStoragePutItemArray& operator=(const FLoreStoragePutItemArray& Other);
	LORECORE_API FLoreStoragePutItemArray& operator=(FLoreStoragePutItemArray&& Other);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_put_item_array_t() const&;
	operator lore_storage_put_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	/** Converts every element of Items afresh, which is what aims the spans at those elements. */
	void RebuildNativeItems();

	TArray<FLoreStoragePutItem>     Items;
	TArray<lore_storage_put_item_t> NativeItems;
};

/**
 * One content address to read, and the range of it to read.
 *
 * Write-only, chaining setters. Self-contained apart from the data-out buffer, which a copy
 * shares rather than duplicates.
 */
class FLoreStorageGetItem
{
public:
	FLoreStorageGetItem() = default;

	/** Caller-chosen id echoed back on every event for this item. */
	FLoreStorageGetItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/** Partition to read from; the zero/default partition rejects with INVALID_ARGUMENTS. */
	FLoreStorageGetItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Content address to read; a zero hash short-circuits to an empty buffer. */
	FLoreStorageGetItem& SetAddress(const FLoreAddress& InAddress) &
	{
		Item.address = InAddress;
		return *this;
	}

	/** First content byte to read, counted from the start of the decompressed content. */
	FLoreStorageGetItem& SetOffset(uint64 InOffset) &
	{
		Item.offset = InOffset;
		return *this;
	}

	/** Content bytes to read from the offset; 0 reads to the end, and a longer range is clamped. */
	FLoreStorageGetItem& SetLength(uint64 InLength) &
	{
		Item.length = InLength;
		return *this;
	}

	/** Stream one payload event per leaf fragment instead of a single reassembled buffer. */
	FLoreStorageGetItem& SetStreaming(bool bInStreaming) &
	{
		Item.streaming = StaticCast<uint8>(bInStreaming);
		return *this;
	}

	/** Cache fetched bytes back to the local store even without the producer's hint. */
	FLoreStorageGetItem& SetLocalCache(bool bInLocalCache) &
	{
		Item.local_cache = StaticCast<uint8>(bInLocalCache);
		return *this;
	}

	/**
	 * Buffer Lore writes the read bytes into instead of delivering them in events; a range larger
	 * than it fails the item. Borrowed, not copied, so it must outlive the call.
	 */
	FLoreStorageGetItem& SetDataOut(TArrayView<uint8> InDataOut) &
	{
		Item.data_out.ptr = InDataOut.GetData();
		Item.data_out.len = StaticCast<uintptr_t>(InDataOut.Num());
		return *this;
	}

	operator lore_storage_get_item_t() const { return Item; }

private:
	lore_storage_get_item_t Item{};
};

/**
 * An owning array of FLoreStorageGetItem.
 *
 * Lifetime: the converted array points into this object's elements, so it is valid for exactly as
 * long as the object is.
 */
class FLoreStorageGetItemArray
{
public:
	FLoreStorageGetItemArray() = default;
	LORECORE_API explicit FLoreStorageGetItemArray(TConstArrayView<FLoreStorageGetItem> InItems);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_get_item_array_t() const&;
	operator lore_storage_get_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	TArray<FLoreStorageGetItem> Items;
};

/**
 * One mutable key to resolve, and the context to read the content it names in.
 *
 * Write-only, chaining setters. Self-contained apart from the data-out buffer, which a copy
 * shares rather than duplicates.
 */
class FLoreStorageGetResolvedItem
{
public:
	FLoreStorageGetResolvedItem() = default;

	/** Caller-chosen id echoed back on every event for this item. */
	FLoreStorageGetResolvedItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/**
	 * Partition to resolve and read within; the zero/default partition rejects with
	 * INVALID_ARGUMENTS.
	 */
	FLoreStorageGetResolvedItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Mutable key to resolve, always read as the resolve key type. */
	FLoreStorageGetResolvedItem& SetKey(const FLoreHash& InKey) &
	{
		Item.key = InKey;
		return *this;
	}

	/** Paired with the resolved hash to address the immutable read; resolving yields only a hash. */
	FLoreStorageGetResolvedItem& SetContext(const FLoreContext& InContext) &
	{
		Item.context = InContext;
		return *this;
	}

	/** Stream one payload event per leaf fragment instead of a single reassembled buffer. */
	FLoreStorageGetResolvedItem& SetStreaming(bool bInStreaming) &
	{
		Item.streaming = StaticCast<uint8>(bInStreaming);
		return *this;
	}

	/** Cache fetched bytes back to the local store even without the producer's hint. */
	FLoreStorageGetResolvedItem& SetLocalCache(bool bInLocalCache) &
	{
		Item.local_cache = StaticCast<uint8>(bInLocalCache);
		return *this;
	}

	/**
	 * Deliver one fragment event per leaf, in content order, in place of payload events, each
	 * carrying the leaf's payload as stored. No leaf is expanded or hash-checked, and streaming is
	 * ignored.
	 */
	FLoreStorageGetResolvedItem& SetFragments(bool bInFragments) &
	{
		Item.fragments = StaticCast<uint8>(bInFragments);
		return *this;
	}

	/**
	 * Buffer Lore writes the content into instead of delivering it in events; content larger than
	 * it fails the item, and fragments rejects it with INVALID_ARGUMENTS. Borrowed, not copied, so
	 * it must outlive the call.
	 */
	FLoreStorageGetResolvedItem& SetDataOut(TArrayView<uint8> InDataOut) &
	{
		Item.data_out.ptr = InDataOut.GetData();
		Item.data_out.len = StaticCast<uintptr_t>(InDataOut.Num());
		return *this;
	}

	operator lore_storage_get_resolved_item_t() const { return Item; }

private:
	lore_storage_get_resolved_item_t Item{};
};

/**
 * An owning array of FLoreStorageGetResolvedItem.
 *
 * Lifetime: the converted array points into this object's elements, so it is valid for exactly as
 * long as the object is.
 */
class FLoreStorageGetResolvedItemArray
{
public:
	FLoreStorageGetResolvedItemArray() = default;
	LORECORE_API explicit FLoreStorageGetResolvedItemArray(
		TConstArrayView<FLoreStorageGetResolvedItem> InItems);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_get_resolved_item_array_t() const&;
	operator lore_storage_get_resolved_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	TArray<FLoreStorageGetResolvedItem> Items;
};

/**
 * One buffer to store, and the mutable key to publish it under.
 *
 * Write-only, chaining setters.
 */
class FLoreStoragePutResolvedItem
{
public:
	FLoreStoragePutResolvedItem() = default;

	/** Caller-chosen id echoed back on this item's completion event. */
	FLoreStoragePutResolvedItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/** Target partition; the zero/default partition rejects with INVALID_ARGUMENTS. */
	FLoreStoragePutResolvedItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Mutable key to publish the stored hash under; a zero key rejects with INVALID_ARGUMENTS. */
	FLoreStoragePutResolvedItem& SetKey(const FLoreHash& InKey) &
	{
		Item.key = InKey;
		return *this;
	}

	/** Dedup tag for the resulting address, and the context a later resolved read must read at. */
	FLoreStoragePutResolvedItem& SetContext(const FLoreContext& InContext) &
	{
		Item.context = InContext;
		return *this;
	}

	/**
	 * Bytes to store; the item takes ownership of the buffer. A zero-length buffer removes the key's
	 * mapping instead of publishing one.
	 */
	LORECORE_API FLoreStoragePutResolvedItem& SetData(TArray<uint8>&& InData) &;

	/** Also publish the content and the mapping to the remote; ignored when there is no remote. */
	FLoreStoragePutResolvedItem& SetRemoteWrite(bool bInRemoteWrite) &
	{
		Item.remote_write = StaticCast<uint8>(bInRemoteWrite);
		return *this;
	}

	/** Tag the fragment so future remote reads always cache it locally. */
	FLoreStoragePutResolvedItem& SetLocalCache(bool bInLocalCache) &
	{
		Item.local_cache = StaticCast<uint8>(bInLocalCache);
		return *this;
	}

	/** Leaf fragment size cap for large buffers; 0 lets the writer choose. */
	FLoreStoragePutResolvedItem& SetFixedSizeChunk(uint64 InFixedSizeChunk) &
	{
		Item.fixed_size_chunk = InFixedSizeChunk;
		return *this;
	}

	/** The data converts to a span into bytes this object owns, so it is ref-qualified. */
	LORECORE_API operator lore_storage_put_resolved_item_t() const&;
	operator lore_storage_put_resolved_item_t() const&& = delete;

private:
	lore_storage_put_resolved_item_t Item{};

	TArray<uint8> Data;
};

/**
 * An owning array of FLoreStoragePutResolvedItem, flattened into the native items the put-resolved
 * verb takes.
 *
 * Lifetime: the flattened items carry spans into the item copies this object keeps, so the
 * converted array is valid for exactly as long as the object is. Copying or moving the object
 * reflattens them, because spans left pointing into the object they came from would dangle.
 */
class FLoreStoragePutResolvedItemArray
{
public:
	FLoreStoragePutResolvedItemArray() = default;
	LORECORE_API explicit FLoreStoragePutResolvedItemArray(
		TArray<FLoreStoragePutResolvedItem>&& InItems);

	LORECORE_API FLoreStoragePutResolvedItemArray(const FLoreStoragePutResolvedItemArray& Other);
	LORECORE_API FLoreStoragePutResolvedItemArray(FLoreStoragePutResolvedItemArray&& Other);
	LORECORE_API FLoreStoragePutResolvedItemArray& operator=(
		const FLoreStoragePutResolvedItemArray& Other);
	LORECORE_API FLoreStoragePutResolvedItemArray& operator=(
		FLoreStoragePutResolvedItemArray&& Other);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_put_resolved_item_array_t() const&;
	operator lore_storage_put_resolved_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	/** Converts every element of Items afresh, which is what aims the spans at those elements. */
	void RebuildNativeItems();

	TArray<FLoreStoragePutResolvedItem>      Items;
	TArray<lore_storage_put_resolved_item_t> NativeItems;
};

/**
 * One content address to look up the stored metadata of.
 *
 * Write-only, chaining setters. Self-contained, so a copy already is a deep copy.
 */
class FLoreStorageGetMetadataItem
{
public:
	FLoreStorageGetMetadataItem() = default;

	/** Caller-chosen id echoed back on this item's completion event. */
	FLoreStorageGetMetadataItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/** Partition to look up; the zero/default partition rejects with INVALID_ARGUMENTS. */
	FLoreStorageGetMetadataItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Content address to look up; a zero hash short-circuits to an empty fragment. */
	FLoreStorageGetMetadataItem& SetAddress(const FLoreAddress& InAddress) &
	{
		Item.address = InAddress;
		return *this;
	}

	operator lore_storage_get_metadata_item_t() const { return Item; }

private:
	lore_storage_get_metadata_item_t Item{};
};

/**
 * An owning array of FLoreStorageGetMetadataItem.
 *
 * Lifetime: the converted array points into this object's elements, so it is valid for exactly as
 * long as the object is.
 */
class FLoreStorageGetMetadataItemArray
{
public:
	FLoreStorageGetMetadataItemArray() = default;
	LORECORE_API explicit FLoreStorageGetMetadataItemArray(
		TConstArrayView<FLoreStorageGetMetadataItem> InItems);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_get_metadata_item_array_t() const&;
	operator lore_storage_get_metadata_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	TArray<FLoreStorageGetMetadataItem> Items;
};

/**
 * One content address to delete.
 *
 * Write-only, chaining setters. Self-contained, so a copy already is a deep copy.
 */
class FLoreStorageObliterateItem
{
public:
	FLoreStorageObliterateItem() = default;

	/** Caller-chosen id echoed back on this item's completion event. */
	FLoreStorageObliterateItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/** Partition to delete from; the zero/default partition rejects with INVALID_ARGUMENTS. */
	FLoreStorageObliterateItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Content address to delete; absence on a side is idempotent success for that side. */
	FLoreStorageObliterateItem& SetAddress(const FLoreAddress& InAddress) &
	{
		Item.address = InAddress;
		return *this;
	}

	operator lore_storage_obliterate_item_t() const { return Item; }

private:
	lore_storage_obliterate_item_t Item{};
};

/**
 * An owning array of FLoreStorageObliterateItem.
 *
 * Lifetime: the converted array points into this object's elements, so it is valid for exactly as
 * long as the object is.
 */
class FLoreStorageObliterateItemArray
{
public:
	FLoreStorageObliterateItemArray() = default;
	LORECORE_API explicit FLoreStorageObliterateItemArray(
		TConstArrayView<FLoreStorageObliterateItem> InItems);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_obliterate_item_array_t() const&;
	operator lore_storage_obliterate_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	TArray<FLoreStorageObliterateItem> Items;
};

/**
 * One mutable key to read.
 *
 * Write-only, chaining setters. Self-contained, so a copy already is a deep copy.
 */
class FLoreStorageMutableLoadItem
{
public:
	FLoreStorageMutableLoadItem() = default;

	/** Caller-chosen id echoed back on this item's completion event. */
	FLoreStorageMutableLoadItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/** Partition to read from; the zero/default partition rejects with INVALID_ARGUMENTS. */
	FLoreStorageMutableLoadItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Key to read. */
	FLoreStorageMutableLoadItem& SetKey(const FLoreHash& InKey) &
	{
		Item.key = InKey;
		return *this;
	}

	/** Kind of value the key refers to. */
	FLoreStorageMutableLoadItem& SetKeyType(lore_key_type_t InKeyType) &
	{
		Item.key_type = InKeyType;
		return *this;
	}

	operator lore_storage_mutable_load_item_t() const { return Item; }

private:
	lore_storage_mutable_load_item_t Item{};
};

/**
 * An owning array of FLoreStorageMutableLoadItem.
 *
 * Lifetime: the converted array points into this object's elements, so it is valid for exactly as
 * long as the object is.
 */
class FLoreStorageMutableLoadItemArray
{
public:
	FLoreStorageMutableLoadItemArray() = default;
	LORECORE_API explicit FLoreStorageMutableLoadItemArray(
		TConstArrayView<FLoreStorageMutableLoadItem> InItems);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_mutable_load_item_array_t() const&;
	operator lore_storage_mutable_load_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	TArray<FLoreStorageMutableLoadItem> Items;
};

/**
 * One mutable key to write.
 *
 * Write-only, chaining setters. Self-contained, so a copy already is a deep copy.
 */
class FLoreStorageMutableStoreItem
{
public:
	FLoreStorageMutableStoreItem() = default;

	/** Caller-chosen id echoed back on this item's completion event. */
	FLoreStorageMutableStoreItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/** Partition to write to; the zero/default partition rejects with INVALID_ARGUMENTS. */
	FLoreStorageMutableStoreItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Key to write. */
	FLoreStorageMutableStoreItem& SetKey(const FLoreHash& InKey) &
	{
		Item.key = InKey;
		return *this;
	}

	/** Value to store; the null value removes the key. */
	FLoreStorageMutableStoreItem& SetValue(const FLoreHash& InValue) &
	{
		Item.value = InValue;
		return *this;
	}

	/** Kind of value the key refers to. */
	FLoreStorageMutableStoreItem& SetKeyType(lore_key_type_t InKeyType) &
	{
		Item.key_type = InKeyType;
		return *this;
	}

	operator lore_storage_mutable_store_item_t() const { return Item; }

private:
	lore_storage_mutable_store_item_t Item{};
};

/**
 * An owning array of FLoreStorageMutableStoreItem.
 *
 * Lifetime: the converted array points into this object's elements, so it is valid for exactly as
 * long as the object is.
 */
class FLoreStorageMutableStoreItemArray
{
public:
	FLoreStorageMutableStoreItemArray() = default;
	LORECORE_API explicit FLoreStorageMutableStoreItemArray(
		TConstArrayView<FLoreStorageMutableStoreItem> InItems);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_mutable_store_item_array_t() const&;
	operator lore_storage_mutable_store_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	TArray<FLoreStorageMutableStoreItem> Items;
};

/**
 * One mutable key to swap, conditional on the value it currently holds.
 *
 * Write-only, chaining setters. Self-contained, so a copy already is a deep copy.
 */
class FLoreStorageMutableCompareAndSwapItem
{
public:
	FLoreStorageMutableCompareAndSwapItem() = default;

	/** Caller-chosen id echoed back on this item's completion event. */
	FLoreStorageMutableCompareAndSwapItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/** Partition to act on; the zero/default partition rejects with INVALID_ARGUMENTS. */
	FLoreStorageMutableCompareAndSwapItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Key to swap. */
	FLoreStorageMutableCompareAndSwapItem& SetKey(const FLoreHash& InKey) &
	{
		Item.key = InKey;
		return *this;
	}

	/** Value the key must currently hold for the swap to take effect; null matches an absent key. */
	FLoreStorageMutableCompareAndSwapItem& SetExpected(const FLoreHash& InExpected) &
	{
		Item.expected = InExpected;
		return *this;
	}

	/** Value to store when the swap takes effect; the null value removes the key. */
	FLoreStorageMutableCompareAndSwapItem& SetValue(const FLoreHash& InValue) &
	{
		Item.value = InValue;
		return *this;
	}

	/** Kind of value the key refers to. */
	FLoreStorageMutableCompareAndSwapItem& SetKeyType(lore_key_type_t InKeyType) &
	{
		Item.key_type = InKeyType;
		return *this;
	}

	operator lore_storage_mutable_compare_and_swap_item_t() const { return Item; }

private:
	lore_storage_mutable_compare_and_swap_item_t Item{};
};

/**
 * An owning array of FLoreStorageMutableCompareAndSwapItem.
 *
 * Lifetime: the converted array points into this object's elements, so it is valid for exactly as
 * long as the object is.
 */
class FLoreStorageMutableCompareAndSwapItemArray
{
public:
	FLoreStorageMutableCompareAndSwapItemArray() = default;
	LORECORE_API explicit FLoreStorageMutableCompareAndSwapItemArray(
		TConstArrayView<FLoreStorageMutableCompareAndSwapItem> InItems);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_mutable_compare_and_swap_item_array_t() const&;
	operator lore_storage_mutable_compare_and_swap_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	TArray<FLoreStorageMutableCompareAndSwapItem> Items;
};

/**
 * One listing of the mutable keys of a kind.
 *
 * Write-only, chaining setters. Self-contained, so a copy already is a deep copy.
 */
class FLoreStorageMutableListItem
{
public:
	FLoreStorageMutableListItem() = default;

	/** Caller-chosen id echoed back on every entry and the terminal event. */
	FLoreStorageMutableListItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/** Partition to list; the zero/default partition lists every accessible partition. */
	FLoreStorageMutableListItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Kind of value to list. */
	FLoreStorageMutableListItem& SetKeyType(lore_key_type_t InKeyType) &
	{
		Item.key_type = InKeyType;
		return *this;
	}

	operator lore_storage_mutable_list_item_t() const { return Item; }

private:
	lore_storage_mutable_list_item_t Item{};
};

/**
 * An owning array of FLoreStorageMutableListItem.
 *
 * Lifetime: the converted array points into this object's elements, so it is valid for exactly as
 * long as the object is.
 */
class FLoreStorageMutableListItemArray
{
public:
	FLoreStorageMutableListItemArray() = default;
	LORECORE_API explicit FLoreStorageMutableListItemArray(
		TConstArrayView<FLoreStorageMutableListItem> InItems);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_mutable_list_item_array_t() const&;
	operator lore_storage_mutable_list_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	TArray<FLoreStorageMutableListItem> Items;
};

/**
 * One piece of content to relocate to another partition or context, preserving its content hash.
 *
 * Write-only, chaining setters. Self-contained, so a copy already is a deep copy.
 */
class FLoreStorageCopyItem
{
public:
	FLoreStorageCopyItem() = default;

	/** Caller-chosen id echoed back on this item's completion event. */
	FLoreStorageCopyItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/** Source partition; the zero/default partition rejects with INVALID_ARGUMENTS. */
	FLoreStorageCopyItem& SetSourcePartition(const FLorePartition& InSourcePartition) &
	{
		Item.source_partition = InSourcePartition;
		return *this;
	}

	/**
	 * Destination partition; the zero/default partition rejects, as does an exact match on the
	 * source partition and context, which would be a no-op.
	 */
	FLoreStorageCopyItem& SetTargetPartition(const FLorePartition& InTargetPartition) &
	{
		Item.target_partition = InTargetPartition;
		return *this;
	}

	/** Source content address; its hash carries over to the destination address unchanged. */
	FLoreStorageCopyItem& SetSourceAddress(const FLoreAddress& InSourceAddress) &
	{
		Item.source_address = InSourceAddress;
		return *this;
	}

	/** Dedup tag for the destination address; may match the source tag or re-tag the payload. */
	FLoreStorageCopyItem& SetTargetContext(const FLoreContext& InTargetContext) &
	{
		Item.target_context = InTargetContext;
		return *this;
	}

	operator lore_storage_copy_item_t() const { return Item; }

private:
	lore_storage_copy_item_t Item{};
};

/**
 * An owning array of FLoreStorageCopyItem.
 *
 * Lifetime: the converted array points into this object's elements, so it is valid for exactly as
 * long as the object is.
 */
class FLoreStorageCopyItemArray
{
public:
	FLoreStorageCopyItemArray() = default;
	LORECORE_API explicit FLoreStorageCopyItemArray(TConstArrayView<FLoreStorageCopyItem> InItems);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_copy_item_array_t() const&;
	operator lore_storage_copy_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	TArray<FLoreStorageCopyItem> Items;
};

/**
 * One file to read and store at a partition and context.
 *
 * Write-only, chaining setters.
 */
class FLoreStoragePutFileItem
{
public:
	FLoreStoragePutFileItem() = default;

	/** Caller-chosen id echoed back on this item's completion event. */
	FLoreStoragePutFileItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/** Target partition; the zero/default partition rejects with INVALID_ARGUMENTS. */
	FLoreStoragePutFileItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Dedup tag stored alongside the content hash in the resulting address. */
	FLoreStoragePutFileItem& SetContext(const FLoreContext& InContext) &
	{
		Item.context = InContext;
		return *this;
	}

	/**
	 * Source path; empty, missing, or non-file rejects with INVALID_ARGUMENTS, and a zero-length
	 * file maps to the zero-hash address.
	 */
	LORECORE_API FLoreStoragePutFileItem& SetPath(FStringView InPath) &;

	/** Opt into remote upload; honored on the remote path, ignored local-only. */
	FLoreStoragePutFileItem& SetRemoteWrite(bool bInRemoteWrite) &
	{
		Item.remote_write = StaticCast<uint8>(bInRemoteWrite);
		return *this;
	}

	/** Tag the resulting fragment so future remote reads always cache it locally. */
	FLoreStoragePutFileItem& SetLocalCache(bool bInLocalCache) &
	{
		Item.local_cache = StaticCast<uint8>(bInLocalCache);
		return *this;
	}

	/** Leaf fragment size cap for large files; 0 lets the writer choose. */
	FLoreStoragePutFileItem& SetFixedSizeChunk(uint64 InFixedSizeChunk) &
	{
		Item.fixed_size_chunk = InFixedSizeChunk;
		return *this;
	}

	/** The path converts to a span into bytes this object owns, so it is ref-qualified. */
	LORECORE_API operator lore_storage_put_file_item_t() const&;
	operator lore_storage_put_file_item_t() const&& = delete;

private:
	lore_storage_put_file_item_t Item{};

	FLoreString Path;
};

/**
 * An owning array of FLoreStoragePutFileItem, flattened into the native items the put-file verb
 * takes.
 *
 * Lifetime: the flattened items carry spans into the item copies this object keeps, so the
 * converted array is valid for exactly as long as the object is. Copying or moving the object
 * reflattens them, because spans left pointing into the object they came from would dangle.
 */
class FLoreStoragePutFileItemArray
{
public:
	FLoreStoragePutFileItemArray() = default;
	LORECORE_API explicit FLoreStoragePutFileItemArray(
		TConstArrayView<FLoreStoragePutFileItem> InItems);

	LORECORE_API FLoreStoragePutFileItemArray(const FLoreStoragePutFileItemArray& Other);
	LORECORE_API FLoreStoragePutFileItemArray(FLoreStoragePutFileItemArray&& Other);
	LORECORE_API FLoreStoragePutFileItemArray& operator=(const FLoreStoragePutFileItemArray& Other);
	LORECORE_API FLoreStoragePutFileItemArray& operator=(FLoreStoragePutFileItemArray&& Other);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_put_file_item_array_t() const&;
	operator lore_storage_put_file_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	/** Converts every element of Items afresh, which is what aims the spans at those elements. */
	void RebuildNativeItems();

	TArray<FLoreStoragePutFileItem>      Items;
	TArray<lore_storage_put_file_item_t> NativeItems;
};

/**
 * One content address to read, and the file to write it to.
 *
 * Write-only, chaining setters.
 */
class FLoreStorageGetFileItem
{
public:
	FLoreStorageGetFileItem() = default;

	/** Caller-chosen id echoed back on this item's completion event. */
	FLoreStorageGetFileItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/** Partition to read from; the zero/default partition rejects with INVALID_ARGUMENTS. */
	FLoreStorageGetFileItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Content address to read; a zero hash truncates the destination file to zero bytes. */
	FLoreStorageGetFileItem& SetAddress(const FLoreAddress& InAddress) &
	{
		Item.address = InAddress;
		return *this;
	}

	/** Destination path; empty rejects with INVALID_ARGUMENTS. */
	LORECORE_API FLoreStorageGetFileItem& SetPath(FStringView InPath) &;

	/** First content byte to write, counted from the start of the decompressed content. */
	FLoreStorageGetFileItem& SetOffset(uint64 InOffset) &
	{
		Item.offset = InOffset;
		return *this;
	}

	/** Content bytes to write from the offset; 0 writes to the end, and the file is sized to it. */
	FLoreStorageGetFileItem& SetLength(uint64 InLength) &
	{
		Item.length = InLength;
		return *this;
	}

	/** Cache fetched fragments back to the local store, not just write them to the path. */
	FLoreStorageGetFileItem& SetLocalCache(bool bInLocalCache) &
	{
		Item.local_cache = StaticCast<uint8>(bInLocalCache);
		return *this;
	}

	/** The path converts to a span into bytes this object owns, so it is ref-qualified. */
	LORECORE_API operator lore_storage_get_file_item_t() const&;
	operator lore_storage_get_file_item_t() const&& = delete;

private:
	lore_storage_get_file_item_t Item{};

	FLoreString Path;
};

/**
 * An owning array of FLoreStorageGetFileItem, flattened into the native items the get-file verb
 * takes.
 *
 * Lifetime: the flattened items carry spans into the item copies this object keeps, so the
 * converted array is valid for exactly as long as the object is. Copying or moving the object
 * reflattens them, because spans left pointing into the object they came from would dangle.
 */
class FLoreStorageGetFileItemArray
{
public:
	FLoreStorageGetFileItemArray() = default;
	LORECORE_API explicit FLoreStorageGetFileItemArray(
		TConstArrayView<FLoreStorageGetFileItem> InItems);

	LORECORE_API FLoreStorageGetFileItemArray(const FLoreStorageGetFileItemArray& Other);
	LORECORE_API FLoreStorageGetFileItemArray(FLoreStorageGetFileItemArray&& Other);
	LORECORE_API FLoreStorageGetFileItemArray& operator=(const FLoreStorageGetFileItemArray& Other);
	LORECORE_API FLoreStorageGetFileItemArray& operator=(FLoreStorageGetFileItemArray&& Other);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_get_file_item_array_t() const&;
	operator lore_storage_get_file_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	/** Converts every element of Items afresh, which is what aims the spans at those elements. */
	void RebuildNativeItems();

	TArray<FLoreStorageGetFileItem>      Items;
	TArray<lore_storage_get_file_item_t> NativeItems;
};

/**
 * One file to store, and the mutable key to publish it under.
 *
 * Write-only, chaining setters.
 */
class FLoreStoragePutFileResolvedItem
{
public:
	FLoreStoragePutFileResolvedItem() = default;

	/** Caller-chosen id echoed back on this item's completion event. */
	FLoreStoragePutFileResolvedItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/** Target partition; the zero/default partition rejects with INVALID_ARGUMENTS. */
	FLoreStoragePutFileResolvedItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Mutable key to publish the stored hash under; a zero key rejects with INVALID_ARGUMENTS. */
	FLoreStoragePutFileResolvedItem& SetKey(const FLoreHash& InKey) &
	{
		Item.key = InKey;
		return *this;
	}

	/** Dedup tag for the resulting address, and the context a later resolved read must read at. */
	FLoreStoragePutFileResolvedItem& SetContext(const FLoreContext& InContext) &
	{
		Item.context = InContext;
		return *this;
	}

	/**
	 * Source path; empty, missing, or non-file rejects with INVALID_ARGUMENTS. A zero-length file
	 * removes the key's mapping instead of publishing one.
	 */
	LORECORE_API FLoreStoragePutFileResolvedItem& SetPath(FStringView InPath) &;

	/** Also publish the content and the mapping to the remote; ignored when there is no remote. */
	FLoreStoragePutFileResolvedItem& SetRemoteWrite(bool bInRemoteWrite) &
	{
		Item.remote_write = StaticCast<uint8>(bInRemoteWrite);
		return *this;
	}

	/** Tag the fragments so future remote reads always cache them locally. */
	FLoreStoragePutFileResolvedItem& SetLocalCache(bool bInLocalCache) &
	{
		Item.local_cache = StaticCast<uint8>(bInLocalCache);
		return *this;
	}

	/** Leaf fragment size cap for large files; 0 lets the writer choose. */
	FLoreStoragePutFileResolvedItem& SetFixedSizeChunk(uint64 InFixedSizeChunk) &
	{
		Item.fixed_size_chunk = InFixedSizeChunk;
		return *this;
	}

	/** The path converts to a span into bytes this object owns, so it is ref-qualified. */
	LORECORE_API operator lore_storage_put_file_resolved_item_t() const&;
	operator lore_storage_put_file_resolved_item_t() const&& = delete;

private:
	lore_storage_put_file_resolved_item_t Item{};

	FLoreString Path;
};

/**
 * An owning array of FLoreStoragePutFileResolvedItem, flattened into the native items the
 * put-file-resolved verb takes.
 *
 * Lifetime: the flattened items carry spans into the item copies this object keeps, so the
 * converted array is valid for exactly as long as the object is. Copying or moving the object
 * reflattens them, because spans left pointing into the object they came from would dangle.
 */
class FLoreStoragePutFileResolvedItemArray
{
public:
	FLoreStoragePutFileResolvedItemArray() = default;
	LORECORE_API explicit FLoreStoragePutFileResolvedItemArray(
		TConstArrayView<FLoreStoragePutFileResolvedItem> InItems);

	LORECORE_API FLoreStoragePutFileResolvedItemArray(
		const FLoreStoragePutFileResolvedItemArray& Other);
	LORECORE_API FLoreStoragePutFileResolvedItemArray(FLoreStoragePutFileResolvedItemArray&& Other);
	LORECORE_API FLoreStoragePutFileResolvedItemArray& operator=(
		const FLoreStoragePutFileResolvedItemArray& Other);
	LORECORE_API FLoreStoragePutFileResolvedItemArray& operator=(
		FLoreStoragePutFileResolvedItemArray&& Other);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_put_file_resolved_item_array_t() const&;
	operator lore_storage_put_file_resolved_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	/** Converts every element of Items afresh, which is what aims the spans at those elements. */
	void RebuildNativeItems();

	TArray<FLoreStoragePutFileResolvedItem>       Items;
	TArray<lore_storage_put_file_resolved_item_t> NativeItems;
};

/**
 * One mutable key to resolve, and the file to write the content it names to.
 *
 * Write-only, chaining setters.
 */
class FLoreStorageGetFileResolvedItem
{
public:
	FLoreStorageGetFileResolvedItem() = default;

	/** Caller-chosen id echoed back on this item's completion event. */
	FLoreStorageGetFileResolvedItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/**
	 * Partition to resolve and read within; the zero/default partition rejects with
	 * INVALID_ARGUMENTS.
	 */
	FLoreStorageGetFileResolvedItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Mutable key to resolve; a zero key rejects with INVALID_ARGUMENTS. */
	FLoreStorageGetFileResolvedItem& SetKey(const FLoreHash& InKey) &
	{
		Item.key = InKey;
		return *this;
	}

	/** Paired with the resolved hash to address the immutable read; resolving yields only a hash. */
	FLoreStorageGetFileResolvedItem& SetContext(const FLoreContext& InContext) &
	{
		Item.context = InContext;
		return *this;
	}

	/** Destination path; empty rejects with INVALID_ARGUMENTS. */
	LORECORE_API FLoreStorageGetFileResolvedItem& SetPath(FStringView InPath) &;

	/** First content byte to write, counted from the start of the decompressed content. */
	FLoreStorageGetFileResolvedItem& SetOffset(uint64 InOffset) &
	{
		Item.offset = InOffset;
		return *this;
	}

	/** Content bytes to write from the offset; 0 writes to the end, and the file is sized to it. */
	FLoreStorageGetFileResolvedItem& SetLength(uint64 InLength) &
	{
		Item.length = InLength;
		return *this;
	}

	/** Cache fetched fragments and the mapping back to the local store, not just write the file. */
	FLoreStorageGetFileResolvedItem& SetLocalCache(bool bInLocalCache) &
	{
		Item.local_cache = StaticCast<uint8>(bInLocalCache);
		return *this;
	}

	/** The path converts to a span into bytes this object owns, so it is ref-qualified. */
	LORECORE_API operator lore_storage_get_file_resolved_item_t() const&;
	operator lore_storage_get_file_resolved_item_t() const&& = delete;

private:
	lore_storage_get_file_resolved_item_t Item{};

	FLoreString Path;
};

/**
 * An owning array of FLoreStorageGetFileResolvedItem, flattened into the native items the
 * get-file-resolved verb takes.
 *
 * Lifetime: the flattened items carry spans into the item copies this object keeps, so the
 * converted array is valid for exactly as long as the object is. Copying or moving the object
 * reflattens them, because spans left pointing into the object they came from would dangle.
 */
class FLoreStorageGetFileResolvedItemArray
{
public:
	FLoreStorageGetFileResolvedItemArray() = default;
	LORECORE_API explicit FLoreStorageGetFileResolvedItemArray(
		TConstArrayView<FLoreStorageGetFileResolvedItem> InItems);

	LORECORE_API FLoreStorageGetFileResolvedItemArray(
		const FLoreStorageGetFileResolvedItemArray& Other);
	LORECORE_API FLoreStorageGetFileResolvedItemArray(FLoreStorageGetFileResolvedItemArray&& Other);
	LORECORE_API FLoreStorageGetFileResolvedItemArray& operator=(
		const FLoreStorageGetFileResolvedItemArray& Other);
	LORECORE_API FLoreStorageGetFileResolvedItemArray& operator=(
		FLoreStorageGetFileResolvedItemArray&& Other);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_get_file_resolved_item_array_t() const&;
	operator lore_storage_get_file_resolved_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	/** Converts every element of Items afresh, which is what aims the spans at those elements. */
	void RebuildNativeItems();

	TArray<FLoreStorageGetFileResolvedItem>       Items;
	TArray<lore_storage_get_file_resolved_item_t> NativeItems;
};

/**
 * One locally-stored content address to push to the remote.
 *
 * Write-only, chaining setters. Self-contained, so a copy already is a deep copy.
 */
class FLoreStorageUploadItem
{
public:
	FLoreStorageUploadItem() = default;

	/** Caller-chosen id echoed back on this item's completion event. */
	FLoreStorageUploadItem& SetId(uint64 InId) &
	{
		Item.id = InId;
		return *this;
	}

	/**
	 * Partition of the local content to push; the zero/default partition rejects with
	 * INVALID_ARGUMENTS.
	 */
	FLoreStorageUploadItem& SetPartition(const FLorePartition& InPartition) &
	{
		Item.partition = InPartition;
		return *this;
	}

	/** Local content address to push; a zero hash is no-op success, already durable. */
	FLoreStorageUploadItem& SetAddress(const FLoreAddress& InAddress) &
	{
		Item.address = InAddress;
		return *this;
	}

	operator lore_storage_upload_item_t() const { return Item; }

private:
	lore_storage_upload_item_t Item{};
};

/**
 * An owning array of FLoreStorageUploadItem.
 *
 * Lifetime: the converted array points into this object's elements, so it is valid for exactly as
 * long as the object is.
 */
class FLoreStorageUploadItemArray
{
public:
	FLoreStorageUploadItemArray() = default;
	LORECORE_API explicit FLoreStorageUploadItemArray(
		TConstArrayView<FLoreStorageUploadItem> InItems);

	/** Points into this object's elements, so it is ref-qualified for the same reason FLoreString's is. */
	LORECORE_API operator lore_storage_upload_item_array_t() const&;
	operator lore_storage_upload_item_array_t() const&& = delete;

	int32 Num() const { return Items.Num(); }

private:
	TArray<FLoreStorageUploadItem> Items;
};
