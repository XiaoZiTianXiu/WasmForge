// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/StringFwd.h"
#include "Memory/MemoryView.h"
#include "Misc/ByteSwap.h"
#include "String/BytesToHex.h"

class FArchive;
class FCbFieldView;
class FCbWriter;
class FPackageId;
class FIoContainerId;

namespace UE::IoChunkId::Private
{
	// Byte layout of a 12-byte FIoChunkId, shared by CreateIoChunkId / CreateBulkDataIoChunkId
	// and the matching accessors (GetChunkType / GetBulkDataChunkGroup / GetIoChunkIndex).
	//
	//   [ 0 .. 7 ] uint64  ChunkId        (FPackageId, network byte order on disk; written raw here)
	//   [ 8 .. 9 ] uint16  ChunkIndex     (multi-output / optional-segment marker; network byte order)
	//   [ 10    ] uint8   ChunkGroup     (FBulkDataCookedIndex value for bulk-data types; 0 otherwise)
	//   [ 11    ] uint8   IoChunkType    (EIoChunkType)
	static constexpr int32 IdSize            = 12;
	static constexpr int32 ChunkIdOffset     = 0;
	static constexpr int32 ChunkIndexOffset  = 8;
	static constexpr int32 ChunkGroupOffset  = 10;
	static constexpr int32 ChunkTypeOffset   = 11;
}

/**
 * Addressable chunk types.
 * 
 * The enumerators have explicitly defined values here to encourage backward/forward
 * compatible updates. 
 * 
 * Also note that for certain discriminators, Zen Store will assume certain things
 * about the structure of the chunk ID so changes must be made carefully.
 * 
 */
enum class EIoChunkType : uint8
{
	Invalid = 0,
	ExportBundleData = 1,
	BulkData = 2,
	OptionalBulkData = 3,
	MemoryMappedBulkData = 4,
	ScriptObjects = 5,
	ContainerHeader = 6,
	ExternalFile = 7,
	ShaderCodeLibrary = 8,
	ShaderCode = 9,
	PackageStoreEntry = 10,
	DerivedData = 11,
	EditorDerivedData = 12,
	PackageResource = 13,
	MAX
};

CORE_API FString LexToString(const EIoChunkType Type);

inline bool IsBulkDataType(const EIoChunkType Type)
{
	if (Type == EIoChunkType::BulkData || Type == EIoChunkType::OptionalBulkData || Type == EIoChunkType::MemoryMappedBulkData)
	{
		return true;
	}
	else
	{
		return false;
	}
}

/**
 * Identifier to a chunk of data.
 */
class FIoChunkId
{
public:
	CORE_API static const FIoChunkId InvalidChunkId;

	friend uint32 GetTypeHash(FIoChunkId InId)
	{
		uint32 Hash = 5381;
		for (int i = 0; i < sizeof Id; ++i)
		{
			Hash = Hash * 33 + InId.Id[i];
		}
		return Hash;
	}

	friend CORE_API FArchive& operator<<(FArchive& Ar, FIoChunkId& ChunkId);
	friend CORE_API FCbWriter& operator<<(FCbWriter& Writer, const FIoChunkId& ChunkId);
	friend CORE_API bool LoadFromCompactBinary(FCbFieldView Field, FIoChunkId& OutChunkId);

	template <typename CharType>
	friend TStringBuilderBase<CharType>& operator<<(TStringBuilderBase<CharType>& Builder, const FIoChunkId& ChunkId)
	{
		UE::String::BytesToHexLower(ChunkId.Id, Builder);
		return Builder;
	}

	CORE_API void ToString(FString& Output) const;
	friend CORE_API FString LexToString(const FIoChunkId& Id);

	inline bool operator ==(const FIoChunkId& Rhs) const
	{
		return 0 == FMemory::Memcmp(Id, Rhs.Id, sizeof Id);
	}

	inline bool operator !=(const FIoChunkId& Rhs) const
	{
		return !(*this == Rhs);
	}

	inline bool operator <(const FIoChunkId& Rhs) const
	{
		return FMemory::Memcmp(Id, Rhs.Id, sizeof Id) < 0;
	}

	inline bool operator >(const FIoChunkId& Rhs) const
	{
		return FMemory::Memcmp(Id, Rhs.Id, sizeof Id) > 0;
	}

	void Set(const void* InIdPtr, SIZE_T InSize)
	{
		check(InSize == sizeof Id);
		FMemory::Memcpy(Id, InIdPtr, sizeof Id);
	}

	void Set(FMemoryView InView)
	{
		check(InView.GetSize() == sizeof Id);
		FMemory::Memcpy(Id, InView.GetData(), sizeof Id);
	}

	inline bool IsValid() const
	{
		return *this != InvalidChunkId;
	}

	inline const uint8* GetData() const { return Id; }
	inline uint32		GetSize() const { return sizeof Id; }

	EIoChunkType GetChunkType() const
	{
		return static_cast<EIoChunkType>(Id[UE::IoChunkId::Private::ChunkTypeOffset]);
	}

	friend class FIoStoreReaderImpl;

	/**
	 * Creates an I/O chunk ID from a 24 character long hexadecimal string.
	 * @return The corresponding I/O chunk ID or an invalid ID if the input string is not in the correct format.
	 */
	CORE_API static FIoChunkId FromHex(FStringView Hex);

private:
	static inline FIoChunkId CreateEmptyId()
	{
		FIoChunkId ChunkId;
		uint8 Data[UE::IoChunkId::Private::IdSize] = { 0 };
		ChunkId.Set(Data, sizeof Data);

		return ChunkId;
	}

	uint8	Id[UE::IoChunkId::Private::IdSize];
};


/** Creates a chunk identifier (generic -- prefer specialized versions where possible). */
inline FIoChunkId CreateIoChunkId(uint64 ChunkId, uint16 ChunkIndex, EIoChunkType IoChunkType)
{
	checkSlow(IoChunkType != EIoChunkType::ExternalFile);	// Use CreateExternalFileChunkId() instead
	checkfSlow(IsBulkDataType(IoChunkType) == false, TEXT("Bulkdata types should call CreateBulkDataIoChunkId instead"));

	using namespace UE::IoChunkId::Private;

	uint8 Data[IdSize] = {0};

	*reinterpret_cast<uint64*>(&Data[ChunkIdOffset])    = ChunkId;
	*reinterpret_cast<uint16*>(&Data[ChunkIndexOffset]) = NETWORK_ORDER16(ChunkIndex);
	*reinterpret_cast<uint8*>(&Data[ChunkTypeOffset])   = static_cast<uint8>(IoChunkType);

	FIoChunkId IoChunkId;
	IoChunkId.Set(Data, IdSize);

	return IoChunkId;
}



/**
 * Used to create a FIoChunkId that references a bulkdata chunk.
 * 
 * TODO Cannot use FBulkDataChunkGroup directly here as it is in CoreUObject
 * 
 * @param ChunkId		FPackageId
 * @param ChunkIndex	MultiOutputIindex [0 = disabled, 1 enabled]
 * @param ChunkGroup	FBulkDataCookedIndex
 * @param IoChunkType	EIoChunkType
 */
inline FIoChunkId CreateBulkDataIoChunkId(uint64 ChunkId, uint16 ChunkIndex, uint8 ChunkGroup, EIoChunkType IoChunkType)
{
	checkSlow(IoChunkType != EIoChunkType::ExternalFile);	// Use CreateExternalFileChunkId() instead
	checkfSlow(IsBulkDataType(IoChunkType), TEXT("CreateBulkDataIoChunkId is only intended for bulkdata types"));

	using namespace UE::IoChunkId::Private;

	uint8 Data[IdSize] = { 0 };

	*reinterpret_cast<uint64*>(&Data[ChunkIdOffset])    = ChunkId;
	*reinterpret_cast<uint16*>(&Data[ChunkIndexOffset]) = NETWORK_ORDER16(ChunkIndex);
	*reinterpret_cast<uint8*>(&Data[ChunkGroupOffset])  = ChunkGroup;
	*reinterpret_cast<uint8*>(&Data[ChunkTypeOffset])   = static_cast<uint8>(IoChunkType);

	FIoChunkId IoChunkId;
	IoChunkId.Set(Data, IdSize);

	return IoChunkId;
}

/**
 * Extracts the ChunkGroup byte ( = FBulkDataCookedIndex value) from a bulk-data chunk id.
 *
 * For non-bulk chunk types (created via CreateIoChunkId, where the ChunkGroup byte is
 * zero-initialized) this returns 0
 */
inline uint8 GetBulkDataChunkGroup(const FIoChunkId& ChunkId)
{
	return ChunkId.GetData()[UE::IoChunkId::Private::ChunkGroupOffset];
}

/**
 * Extracts the ChunkIndex (multi-output / optional-segment marker) from a chunk id.
 *
 * Inverse of the ChunkIndex parameter of CreateIoChunkId / CreateBulkDataIoChunkId. Value is
 * typically 0 (normal segment) or 1 (optional segment).
 */
inline uint16 GetIoChunkIndex(const FIoChunkId& ChunkId)
{
	const uint8* Data = ChunkId.GetData();
	return NETWORK_ORDER16(*reinterpret_cast<const uint16*>(&Data[UE::IoChunkId::Private::ChunkIndexOffset]));
}

/** Returns a package data I/O chunk ID for the specified package ID. */
CORE_API FIoChunkId CreatePackageDataChunkId(const FPackageId& PackageId);

/** Returns a file data I/O chunk ID for the specified filename. */
CORE_API FIoChunkId CreateExternalFileChunkId(const FStringView Filename);

/** Returns a container header I/O chunk ID. */
CORE_API FIoChunkId CreateContainerHeaderChunkId(const FIoContainerId& ContainerId);
