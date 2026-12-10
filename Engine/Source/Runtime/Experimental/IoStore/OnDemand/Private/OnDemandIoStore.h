// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Algo/BinarySearch.h"
#include "Async/Async.h"
#include "Async/Mutex.h"
#include "Async/SharedMutex.h"
#include "Containers/AnsiString.h"
#include "Containers/BitArray.h"
#include "Containers/SortedSet.h"
#include "DiskCacheGovernor.h"
#include "IO/HttpIoDispatcher.h"
#include "IO/IoBuffer.h"
#include "IO/IoChunkEncoding.h"
#include "IO/IoChunkId.h"
#include "IO/IoHash.h"
#include "IO/IoStoreOnDemandInternals.h"
#include "IO/OnDemandDevelopmentExtension.h"
#include "IO/Serialization/OnDemandContainerToc.h"
#include "IasHostGroup.h"
#include "Misc/AES.h"
#include "Misc/EnumClassFlags.h"

#include <atomic>

enum class EForkProcessRole : uint8;

struct FIoContainerHeader;
using FSharedContainerHeader		= TSharedPtr<FIoContainerHeader>;

namespace UE::IoStore
{

class FOnDemandDebugCommands;
class FOnDemandContentInstaller;
struct FOnDemandInstallCacheConfig;
enum class ELogOnDemandCacheUsage : uint8;

using FSharedPackageStoreBackend	= TSharedPtr<class IOnDemandPackageStoreBackend>;
using FSharedInstallCache			= TSharedPtr<class IOnDemandInstallCache>;
using FSharedHttpIoBackend			= TSharedPtr<class IOnDemandHttpIoDispatcherBackend>;

///////////////////////////////////////////////////////////////////////////////
bool IsDevModeEnabled();
bool IsPackageStreamingEnabled();

///////////////////////////////////////////////////////////////////////////////
enum class EOnDemandContainerFlags : uint8
{
	None					= 0,
	PendingEncryptionKey	= (1 << 0),
	Mounted					= (1 << 1),
	StreamOnDemand			= (1 << 2),
	InstallOnDemand			= (1 << 3),
	Encrypted				= (1 << 4),
	WithSoftReferences		= (1 << 5),
	PendingHostGroup		= (1 << 6),
	Last = PendingHostGroup
};
ENUM_CLASS_FLAGS(EOnDemandContainerFlags);

///////////////////////////////////////////////////////////////////////////////
using FOnDemandPartitionEntry			= UE::IoStore::Serialization::V2::FOnDemandPartitionEntry;
using FOnDemandChunkEntry				= UE::IoStore::Serialization::V2::FOnDemandChunkEntry;
using FOnDemandTagSet					= UE::IoStore::Serialization::V2::FOnDemandTagSetEntry;
using FOnDemandTocStorage				= UE::IoStore::Serialization::FOnDemandTocStorage;
using FOnDemandContainerTocHeaderView	= UE::IoStore::Serialization::V2::FOnDemandContainerTocHeaderView;
using FOnDemandPartitionHash			= UE::IoStore::Serialization::V2::FOnDemandPartitionHash;
using FOnDemandChunkHash				= UE::IoStore::Serialization::V2::FOnDemandChunkHash;
using FSharedOnDemandContainer			= TSharedPtr<struct FOnDemandContainer>;

///////////////////////////////////////////////////////////////////////////////
struct FOnDemandChunkEntryReferences
{
	inline void		Init(int32 NumChunks);
	inline void		AddRef(int32 Index);
	inline void		Release(int32 Index);
	inline int32	GetRefCount(int32 Index) const;

	mutable TArray<std::atomic_int32_t> RefCounts;
};

///////////////////////////////////////////////////////////////////////////////
void FOnDemandChunkEntryReferences::Init(int32 NumChunks)
{
	RefCounts.SetNum(NumChunks);
	for (std::atomic_int32_t& RefCont : RefCounts)
	{
		RefCont.store(0);
	}
}

void FOnDemandChunkEntryReferences::AddRef(int32 Index)
{
	const int32 Prev = RefCounts[Index].fetch_add(1, std::memory_order_acq_rel);
	check(Prev >= 0);
}

void FOnDemandChunkEntryReferences::Release(int32 Index)
{
	const int32 Prev = RefCounts[Index].fetch_sub(1, std::memory_order_acq_rel);
	check(Prev > 0);
}

int32 FOnDemandChunkEntryReferences::GetRefCount(int32 Index) const
{
	return RefCounts[Index].load(std::memory_order_relaxed);
}

///////////////////////////////////////////////////////////////////////////////
struct FOnDemandContainer
{
	FString									UniqueName() const;
	inline FString							Name() const;
	FIoContainerId							ContainerId() const { return HeaderView.ContainerId(); }
	const FGuid&							EncryptionKeyGuid() const { return HeaderView.EncryptionKeyGuid(); }
	uint32									BlockSize() const { return HeaderView.BlockSize(); }
	inline int32							GetNumChunks() const;
	inline int32							FindChunkEntryIndex(const FIoChunkId& ChunkId) const;
	inline const FOnDemandChunkEntry*		FindChunkEntry(const FIoChunkId& ChunkId, int32* OutIndex = nullptr) const;
	inline TBitArray<>						GetReferencedChunkEntries() const;

											// NOTE: Reference tracking are only setup for containers
											// with EOnDemandContainerFlags::InstallOnDemand or when package streaming is enabled.
	inline bool								IsReferenced(int32 ChunkEntryIndex) const; 
	inline bool								IsReferenced() const;

	inline FAnsiString						GetTestUrl();
	bool									HasAnyFlags(EOnDemandContainerFlags Contains) const { return EnumHasAnyFlags(Flags, Contains); }
	bool									HasAllFlags(EOnDemandContainerFlags Contains) const { return EnumHasAllFlags(Flags, Contains); }

	FAES::FAESKey							EncryptionKey;
	FOnDemandTocStorage						Storage;
	FOnDemandContainerTocHeaderView			HeaderView;
	FIoBuffer								ContainerHeaderChunk;
	FSharedContainerHeader					Header;
	FIASHostGroup							HostGroup;
	FString									MountId;
	TConstArrayView<FOnDemandPartitionEntry> PartitionEntries;
	TConstArrayView<FIoChunkId>				ChunkIds;
	TConstArrayView<FOnDemandChunkEntry> 	ChunkEntries;
	TConstArrayView<uint32>					BlockSizes;
	TConstArrayView<FIoBlockHash>			BlockHashes;
	TConstArrayView<FOnDemandTagSet>		TagSets;
	TConstArrayView<uint32>					TagSetIndices;
	FOnDemandChunkEntryReferences			ChunkReferences;
	FIoRelativeUrl							RelativeUrl;
	FName									CompressionFormat;
	FName									HostGroupName = FOnDemandHostGroup::DefaultName;
	EOnDemandContainerFlags 				Flags = EOnDemandContainerFlags::None;
};

///////////////////////////////////////////////////////////////////////////////
inline FString FOnDemandContainer::Name() const
{
	return FString(HeaderView.ContainerName());
}

int32 FOnDemandContainer::GetNumChunks() const
{
	return ChunkIds.Num();
}

int32 FOnDemandContainer::FindChunkEntryIndex(const FIoChunkId& ChunkId) const
{
	if (const int32 Index = Algo::LowerBound(ChunkIds, ChunkId); Index < ChunkIds.Num())
	{
		if (ChunkIds[Index] == ChunkId)
		{
			return Index;
		}
	}

	return INDEX_NONE;
}

const FOnDemandChunkEntry* FOnDemandContainer::FindChunkEntry(const FIoChunkId& ChunkId, int32* OutIndex) const
{
	if (int32 Index = FindChunkEntryIndex(ChunkId); Index != INDEX_NONE)
	{
		if (OutIndex != nullptr)
		{
			*OutIndex = Index;
		}
		return &ChunkEntries[Index];
	}

	return nullptr;
}

TBitArray<> FOnDemandContainer::GetReferencedChunkEntries() const
{
	const int32 Num = ChunkEntries.Num();
	TBitArray<> Indices;
	Indices.SetNum(Num, false);

	for (int32 Idx = 0; Idx < Num; ++Idx)
	{
		Indices[Idx] = ChunkReferences.GetRefCount(Idx) > 0;
	}

	return Indices;
}

bool FOnDemandContainer::IsReferenced(int32 ChunkEntryIndex) const
{
	return ChunkReferences.GetRefCount(ChunkEntryIndex) > 0;
}

bool FOnDemandContainer::IsReferenced() const
{
	// By default content tracking is only used for installed content
	if (HasAnyFlags(EOnDemandContainerFlags::StreamOnDemand) && !IsPackageStreamingEnabled())
	{
		return false;
	}

	for (int32 Idx = 0, Num = ChunkEntries.Num(); Idx < Num; ++Idx)
	{
		if (ChunkReferences.GetRefCount(Idx) > 0)
		{
			return true;
		}
	}

	return false;
}

FAnsiString FOnDemandContainer::GetTestUrl()
{
	if (ChunkEntries.IsEmpty())
	{
		return FAnsiString();
	}

	TAnsiStringBuilder<41> HashString;
	HashString << PartitionEntries[ChunkEntries[0].PartitionIndex].Hash;

	TAnsiStringBuilder<256> Url;
	Url << RelativeUrl.GetView()
		<< "/" << HashString.ToView().Left(2)
		<< "/" << HashString
		<< UE::IoStore::Serialization::FOnDemandFileExt::Partition;

	return Url.ToString();
}

///////////////////////////////////////////////////////////////////////////////
struct FOnDemandChunkInfo
{
											FOnDemandChunkInfo() = default;
											FOnDemandChunkInfo(const FOnDemandChunkInfo& Other)
												: SharedContainer(Other.SharedContainer)
												, Entry(Other.Entry) { }
											FOnDemandChunkInfo(FOnDemandChunkInfo&& Other)
												: SharedContainer(MoveTemp(Other.SharedContainer))
												, Entry(Other.Entry) { }

	const FOnDemandChunkHash&				Hash() const { return Entry.Hash; }
	inline const FIoChunkId&				Id() const;
	const FIoHash&							PartitionHash() const { return SharedContainer->PartitionEntries[Entry.PartitionIndex].Hash; }
	uint32									PartitionOffset() const { return Entry.PartitionOffset; }
	uint32									RawSize() const { return Entry.RawSize; }
	uint32									EncodedSize() const { return Entry.EncodedSize; }
	uint32									DiskSize() const { return Entry.GetDiskSize(); }
	uint32									BlockSize() const { return SharedContainer->BlockSize(); }
	FName									CompressionFormat() const { return SharedContainer->CompressionFormat; }
	FMemoryView								EncryptionKey() const { return FMemoryView(SharedContainer->EncryptionKey.Key, FAES::FAESKey::KeySize); }
	inline TConstArrayView<uint32>			Blocks() const;
	inline TConstArrayView<FIoBlockHash>	BlockHashes() const;
	FIoRelativeUrl							RelativeUrl() const { return SharedContainer->RelativeUrl; }
	const FOnDemandChunkEntry&				ChunkEntry() const { return Entry; }
	inline const FIASHostGroup&				HostGroup() const;
	FName									HostGroupName() const { return SharedContainer->HostGroupName; }

	bool									IsValid() const { return SharedContainer.IsValid(); }
	operator								bool() const { return IsValid(); }
	
	inline static FOnDemandChunkInfo		Find(FSharedOnDemandContainer Container, const FIoChunkId& ChunkId);

	static const FOnDemandChunkEntry		NullEntry;

	explicit FOnDemandChunkInfo(FSharedOnDemandContainer InContainer, const FOnDemandChunkEntry& InEntry = FOnDemandChunkInfo::NullEntry)
		: SharedContainer(InContainer)
		, Entry(InEntry)
	{
		check(
			(&Entry == &NullEntry) || (
				(SharedContainer != nullptr) &&
				(SharedContainer->ChunkEntries.Num() > 0) &&
				(&Entry >= SharedContainer->ChunkEntries.GetData()) && 
				(&Entry <= &SharedContainer->ChunkEntries.Last())
			)
		);
	}

	FSharedOnDemandContainer	SharedContainer;
	const FOnDemandChunkEntry&	Entry = NullEntry;
};

const FIoChunkId& FOnDemandChunkInfo::Id() const
{
	if (&Entry == &NullEntry)
	{
		return FIoChunkId::InvalidChunkId;
	}

	const int32 Index = IntCastChecked<int32>(&Entry - SharedContainer->ChunkEntries.GetData());
	return SharedContainer->ChunkIds[Index];
}

TConstArrayView<uint32> FOnDemandChunkInfo::Blocks() const
{
	// When the chunk entry has a single compression block the block size is inlined into the block info as the first 4 bytes
	return Entry.BlockInfo.Count() > 1
		? TConstArrayView<uint32>(SharedContainer->BlockSizes.GetData() + Entry.BlockInfo.Offset(), Entry.BlockInfo.Count())
		: TConstArrayView<uint32>(Entry.BlockInfo.Data(), 1);
}

TConstArrayView<FIoBlockHash> FOnDemandChunkInfo::BlockHashes() const
{
	// When the chunk entry has a single compression block the block hash is inlined into the block info as the second 4 bytes
	return SharedContainer->BlockHashes.IsEmpty()
		? TConstArrayView<FIoBlockHash>()
		: Entry.BlockInfo.Count() > 1
			? TConstArrayView<FIoBlockHash>(SharedContainer->BlockHashes.GetData() + Entry.BlockInfo.Offset(), Entry.BlockInfo.Count())
			: TConstArrayView<FIoBlockHash>(Entry.BlockInfo.Data() + 1, 1);
}

const FIASHostGroup& FOnDemandChunkInfo::HostGroup() const
{
	return SharedContainer->HostGroup;
}

FOnDemandChunkInfo FOnDemandChunkInfo::Find(FSharedOnDemandContainer Container, const FIoChunkId& ChunkId)
{
	check(Container.IsValid());
	if (const FOnDemandChunkEntry* Entry = Container->FindChunkEntry(ChunkId))
	{
		return FOnDemandChunkInfo(Container, *Entry);
	}

	return FOnDemandChunkInfo();
}

///////////////////////////////////////////////////////////////////////////////
struct FOnDemandChunkInfoListBase
{
											FOnDemandChunkInfoListBase() = default;
											explicit FOnDemandChunkInfoListBase(FSharedOnDemandContainer InContainer)
												: SharedContainer(MoveTemp(InContainer))
											{}

	const FOnDemandChunkHash&				Hash(int32 Index) const { return ChunkEntry(Index).Hash; }
	const FIoChunkId&						Id(int32 Index) const { return SharedContainer->ChunkIds[Index]; }
	const FIoHash&							PartitionHash(int32 Index) const { return SharedContainer->PartitionEntries[ChunkEntry(Index).PartitionIndex].Hash; }
	uint32									PartitionOffset(int32 Index) const { return ChunkEntry(Index).PartitionOffset; }
	uint32									RawSize(int32 Index) const { return ChunkEntry(Index).RawSize; }
	uint32									EncodedSize(int32 Index) const { return ChunkEntry(Index).EncodedSize; }
	uint32									DiskSize(int32 Index) const { return ChunkEntry(Index).GetDiskSize(); }
	uint32									BlockSize() const { return SharedContainer->BlockSize(); }
	FName									CompressionFormat() const { return SharedContainer->CompressionFormat; }
	FMemoryView								EncryptionKey() const { return FMemoryView(SharedContainer->EncryptionKey.Key, FAES::FAESKey::KeySize); }
	inline TConstArrayView<uint32>			Blocks(int32 Index) const;
	inline TConstArrayView<FIoBlockHash>	BlockHashes(int32 Index) const;
	FIoRelativeUrl							RelativeUrl() const { return SharedContainer->RelativeUrl; }
	const FOnDemandChunkEntry&				ChunkEntry(int32 Index) const { return SharedContainer->ChunkEntries[Index]; }
	inline const FIASHostGroup&				HostGroup() const;
	FName									HostGroupName() const { return SharedContainer->HostGroupName; }

	bool									IsValid() const { return SharedContainer.IsValid(); }
	operator								bool() const { return IsValid(); }

	FSharedOnDemandContainer				SharedContainer;
};

TConstArrayView<uint32> FOnDemandChunkInfoListBase::Blocks(int32 Index) const
{
	const FOnDemandChunkEntry& E = ChunkEntry(Index);
	// When the chunk entry has a single compression block the block size is inlined into the block info as the first 4 bytes
	return E.BlockInfo.Count() > 1
		? TConstArrayView<uint32>(SharedContainer->BlockSizes.GetData() + E.BlockInfo.Offset(), E.BlockInfo.Count())
		: TConstArrayView<uint32>(E.BlockInfo.Data(), 1);
}

TConstArrayView<FIoBlockHash> FOnDemandChunkInfoListBase::BlockHashes(int32 Index) const
{
	const FOnDemandChunkEntry& E = ChunkEntry(Index);
	// When the chunk entry has a single compression block the block hash is inlined into the block info as the second 4 bytes
	return SharedContainer->BlockHashes.IsEmpty()
		? TConstArrayView<FIoBlockHash>()
		: E.BlockInfo.Count() > 1
			? TConstArrayView<FIoBlockHash>(SharedContainer->BlockHashes.GetData() + E.BlockInfo.Offset(), E.BlockInfo.Count())
			: TConstArrayView<uint32>(E.BlockInfo.Data() + 1, 1);
}

const FIASHostGroup& FOnDemandChunkInfoListBase::HostGroup() const
{
	return SharedContainer->HostGroup;
}

///////////////////////////////////////////////////////////////////////////////
// NOTE: Hash and equality only used the index part 
struct FOnDemandChunkInfoIndex
{
	static constexpr uint32 MaxIndexBits = 30;
	static constexpr uint32 InvalidIndex = (1u << MaxIndexBits) - 1; // reserved sentinel

	FOnDemandChunkInfoIndex()
		: Data(~uint32(0))
	{ }

	FOnDemandChunkInfoIndex(int32 ChunkEntryIndex, bool bInReferenced = false)
	{
		if (ChunkEntryIndex < 0)
		{
			Data = ~uint32(0);
		}
		else
		{
			check(uint32(ChunkEntryIndex) < InvalidIndex);
			Index		= uint32(ChunkEntryIndex);
			bReferenced = bInReferenced ? 1u : 0u;
			_NotUsed	= 0;
		}
	}

	int32	ChunkIndex() const			{ return int32(Index); }
	bool	IsReferenced() const		{ return bReferenced != 0; }
	void	SetReferenced(bool bValue)	{ bReferenced = bValue ? 1u : 0u; }
	bool	IsValid() const				{ return Index != InvalidIndex; }

	friend inline bool operator==(FOnDemandChunkInfoIndex LHS, FOnDemandChunkInfoIndex RHS)
	{
		return LHS.Index == RHS.Index;
	}

	friend inline bool operator!=(FOnDemandChunkInfoIndex LHS, FOnDemandChunkInfoIndex RHS)
	{
		return LHS.Index != RHS.Index;
	}

	friend inline bool operator<(FOnDemandChunkInfoIndex LHS, FOnDemandChunkInfoIndex RHS)
	{
		return LHS.Index < RHS.Index;
	}

	friend inline uint32 GetTypeHash(FOnDemandChunkInfoIndex Idx)
	{
		return GetTypeHash(Idx.Index);
	}

private:
	union
	{
		struct
		{
			uint32 Index: 30;
			uint32 bReferenced: 1;
			uint32 _NotUsed: 1;
		};
		uint32 Data;
	};
};
static_assert(sizeof(FOnDemandChunkInfoIndex) == sizeof(uint32));

///////////////////////////////////////////////////////////////////////////////
template<typename Allocator /*= FDefaultAllocator*/>
struct TOnDemandChunkInfoList : public FOnDemandChunkInfoListBase
{
	using FStorage = TSortedSet<FOnDemandChunkInfoIndex>;

	TOnDemandChunkInfoList() = default;

	explicit TOnDemandChunkInfoList(FSharedOnDemandContainer InContainer)
		: FOnDemandChunkInfoListBase(MoveTemp(InContainer))
	{}

	int32 Num() const { return Indices.Num(); }

	void Add(int32 EntryIndex)
	{
		check(EntryIndex != INDEX_NONE);
		Indices.FindOrAdd(FOnDemandChunkInfoIndex(EntryIndex));
	}

	inline uint64 TotalDiskSize() const
	{
		uint64 OutDiskSize = 0;
		for (FOnDemandChunkInfoIndex Idx : Indices)
		{
			OutDiskSize += DiskSize(Idx.ChunkIndex());
		}

		return OutDiskSize;
	}

	void AddRef(int32 ChunkEntryIndex)
	{
		FOnDemandChunkInfoIndex* Found = Indices.Find(FOnDemandChunkInfoIndex(ChunkEntryIndex));
		checkSlow(Found != nullptr);
		if (Found->IsReferenced() == false)
		{
			SharedContainer->ChunkReferences.AddRef(ChunkEntryIndex);
			Found->SetReferenced(true);
		}
	}

	void AddRef(FOnDemandChunkInfoIndex& Idx)
	{
		if (Idx.IsReferenced() == false)
		{
			SharedContainer->ChunkReferences.AddRef(Idx.ChunkIndex());
			Idx.SetReferenced(true);
		}
	}

	void AddRefs()
	{
		for (FOnDemandChunkInfoIndex& Idx : Indices)
		{
			if (Idx.IsReferenced() == false)
			{
				SharedContainer->ChunkReferences.AddRef(Idx.ChunkIndex());
				Idx.SetReferenced(true);
			}
		}
	}

	void ReleaseRefs()
	{
		for (FOnDemandChunkInfoIndex& Idx : Indices)
		{
			if (Idx.IsReferenced())
			{
				SharedContainer->ChunkReferences.Release(Idx.ChunkIndex());
				Idx.SetReferenced(false);
			}
		}
	}

	void AddRefsFrom(TOnDemandChunkInfoList&& Other)
	{
		// Append entries from the other list and update the container ref counts accordingly
		// NOTE: There's room for optimization here
		check(SharedContainer == Other.SharedContainer);

		for (FOnDemandChunkInfoIndex& OtherIndex : Other.Indices)
		{
			AddRef(Indices.FindOrAdd(FOnDemandChunkInfoIndex(OtherIndex.ChunkIndex())));
		}

		Other.ReleaseRefs();
	}

	SIZE_T GetAllocatedSize() const
	{
		return Indices.GetAllocatedSize();
	}

	void ReleaseRefsAndEmpty()
	{
		ReleaseRefs();
		Indices.Empty();
	}

	template<typename Callable>
	void ForEachChunkEntry(Callable&& Fn) const
	{
		for (const FOnDemandChunkInfoIndex& Idx : Indices)
		{
			const int32 EntryIndex = Idx.ChunkIndex();
			Fn(SharedContainer->ChunkIds[EntryIndex], SharedContainer->ChunkEntries[EntryIndex]);
		}
	}

	auto begin()		{ return Indices.begin(); }
	auto end()			{ return Indices.end(); }
	auto begin() const	{ return Indices.begin(); }
	auto end() const	{ return Indices.end(); }

private:
	FStorage Indices;
};

using FOnDemandChunkInfoList = TOnDemandChunkInfoList<FDefaultAllocator>;

///////////////////////////////////////////////////////////////////////////////
struct FOnDemandResolvedChunkEntries
{
	inline FOnDemandChunkInfoList&	AddContainer(FSharedOnDemandContainer Container);
	inline void						AddRefsFrom(FOnDemandResolvedChunkEntries&& Other);
	inline void						ReleaseRefsAndEmpty();
	inline int32					ChunkCount() const;
	inline SIZE_T					GetAllocatedSize() const;
	
	auto begin()					{ return Entries.begin(); }
	auto end()						{ return Entries.end(); }
	auto begin() const				{ return Entries.begin(); }
	auto end() const				{ return Entries.end(); }

	FOnDemandChunkInfoList&			operator[](int32 Idx)		{ return Entries[Idx]; }
	const FOnDemandChunkInfoList&	operator[](int32 Idx) const { return Entries[Idx]; }

	TArray<FOnDemandChunkInfoList> Entries;
};

///////////////////////////////////////////////////////////////////////////////
FOnDemandChunkInfoList& FOnDemandResolvedChunkEntries::AddContainer(FSharedOnDemandContainer Container)
{
	for (FOnDemandChunkInfoList& Indices : Entries)
	{
		if (Indices.SharedContainer == Container)
		{
			return Indices;
		}
	}

	return Entries.Emplace_GetRef(Container);
}

void FOnDemandResolvedChunkEntries::AddRefsFrom(FOnDemandResolvedChunkEntries&& Other)
{
	for (FOnDemandChunkInfoList& OtherEntries : Other.Entries)
	{
		FOnDemandChunkInfoList& NewOrExisting = AddContainer(OtherEntries.SharedContainer);
		NewOrExisting.AddRefsFrom(MoveTemp(OtherEntries));
	}
}

void FOnDemandResolvedChunkEntries::ReleaseRefsAndEmpty()
{
	for (FOnDemandChunkInfoList& List : Entries)
	{
		List.ReleaseRefsAndEmpty();
	}	
}

int32 FOnDemandResolvedChunkEntries::ChunkCount() const
{
	int32 Total = 0;
	for (const FOnDemandChunkInfoList& List : Entries)
	{
		Total += List.Num();
	}
	return Total;
}

SIZE_T FOnDemandResolvedChunkEntries::GetAllocatedSize() const
{
	SIZE_T Total = 0;
	for (const FOnDemandChunkInfoList& List : Entries)
	{
		Total += List.GetAllocatedSize();
	}
	return Total;
}

using FSharedOnDemandResolvedChunkEntries = TSharedPtr<FOnDemandResolvedChunkEntries, ESPMode::ThreadSafe>;

///////////////////////////////////////////////////////////////////////////////
/** Flush last access args. */
struct FOnDemandFlushLastAccessArgs
{
	FSharedOnDemandResolvedChunkEntries ResolvedChunks;
	bool bForceLastAccessDirty = true;
};

/** Result from flushing cache last access times. */
struct FOnDemandFlushLastAccessResult
{
	/** Returns True if the request succeeded. */
	bool IsOk() const { return Error.IsSet() == false; }
	/** Duration in seconds. */
	double DurationInSeconds = 0.0;
	/** Error information about the request. */ 
	TOptional<UE::UnifiedError::FError> Error;
};

/** Flush last access completion callback. */
using FOnDemandFlushLastAccessCompleted = TUniqueFunction<void(FOnDemandFlushLastAccessResult)>;

///////////////////////////////////////////////////////////////////////////////
class FOnDemandIoStore
	: public TSharedFromThis<FOnDemandIoStore, ESPMode::ThreadSafe>
	, public IOnDemandIoStore
{
	struct FMountRequest
	{
		FOnDemandMountArgs		Args;
		FOnDemandMountCompleted	OnCompleted;
		double					DurationInSeconds = 0.0;
	};

	using FSharedMountRequest	= TSharedRef<FMountRequest>;

public:
	UE_NONCOPYABLE(FOnDemandIoStore);

										FOnDemandIoStore();
										~FOnDemandIoStore();

	FOnDemandChunkInfo					GetStreamingChunkInfo(const FIoChunkId& ChunkId);
	FOnDemandChunkInfo					GetInstalledChunkInfo(const FIoChunkId& ChunkId, EIoErrorCode& OutErrorCode);

#if !UE_BUILD_SHIPPING
	/** Used to access a number of FIoChunkId that exist in the system when running tests and is not intended for production use */
	TArray<FIoChunkId>					DebugFindStreamingChunkIds(int32 NumToFind);
#endif //!UE_BUILD_SHIPPING
	void								GetReferencedContent(TArray<FSharedOnDemandContainer>& OutContainers, TArray<TBitArray<>>& OutChunkEntryIndices);
	virtual bool						GatherOnScreenStatLines(TArray<FIaxStatLine>& OutLines) const override;

	// IOnDemandIoStore interface
	virtual FIoStatus					Initialize() override;
	virtual FIoStatus					InitializePostHotfix() override;
	virtual FOnDemandRegisterHostGroupResult RegisterHostGroup(FOnDemandRegisterHostGroupArgs&& Args) override;
	virtual void						Mount(FOnDemandMountArgs&& Args, FOnDemandMountCompleted&& OnCompleted) override;
	virtual FOnDemandInstallRequest 	Install(FOnDemandInstallArgs&& Args,
											FOnDemandInstallCompleted&& OnCompleted,
											FOnDemandInstallProgressed&& OnProgress = nullptr) override;
	virtual void						Purge(FOnDemandPurgeArgs&& Args, FOnDemandPurgeCompleted&& OnCompleted) override;
	virtual void						Defrag(FOnDemandDefragArgs&& Args, FOnDemandDefragCompleted&& OnCompleted) override;
	virtual void						Verify(FOnDemandVerifyCacheCompleted&& OnCompleted) override;	
	virtual FIoStatus					Unmount(FStringView MountId) override;
	virtual TIoStatusOr<FOnDemandInstallSizeResult> GetInstallSize(const FOnDemandGetInstallSizeArgs& Args) const override;
	virtual FIoStatus					GetInstallSizesByMountId(const FOnDemandGetInstallSizeArgs& Args, TMap<FString, uint64>& OutSizesByMountId) const override;
	virtual FIoStatus					GetIsOnDemand(TConstArrayView<FOnDemandIsOnDemandArgs> Args, TArrayView<FOnDemandIsOnDemandResult> OutResults) const override;
	virtual FOnDemandCacheUsage			GetCacheUsage(const FOnDemandGetCacheUsageArgs& Args) const override;
	virtual void						DumpMountedContainersToLog() const override;
	virtual bool						IsOnDemandStreamingEnabled() const override;
	virtual void						SetStreamingOptions(EOnDemandStreamingOptions Options) override;
	virtual void						GetHttpStats(FOnDemandHttpStats& Out) const override;
	virtual void						ReportAnalytics(TArray<FAnalyticsEventAttribute>& OutAnalyticsArray) const override;
	virtual TUniquePtr<IAnalyticsRecording> StartAnalyticsRecording() const override;
	virtual void						OnImmediateAnalytic(FOnDemandImmediateAnalyticHandler EventHandler) override;
	virtual void						SetDevelopmentExtension(FSharedOnDemandDevelopmentExtension Ext) override;
	virtual bool						IsDevelopmentModeEnabled() const override;
	virtual void						CancelInstallRequest(FSharedInternalInstallRequest InstallRequest) override;
	virtual void						UpdateInstallRequestPriority(FSharedInternalInstallRequest InstallRequest, int32 NewPriority) override;
	virtual void						ReleaseContent(FOnDemandInternalContentHandle& ContentHandle) override;

	IOnDemandDevelopmentExtension*		TryGetDevelopmentExtension() { return DevExt.Get(); }
	TArray<FSharedOnDemandContainer>	GetMountedContainers(EOnDemandContainerFlags ContainerFlags = EOnDemandContainerFlags::None) const;
	void								FlushLastAccess(FOnDemandFlushLastAccessArgs&& Args, FOnDemandFlushLastAccessCompleted&& OnCompleted);

private:
	friend class FOnDemandContentInstaller;

	FIoStatus							GetContainersForInstall(
											FStringView MountId, 
											TSet<FSharedOnDemandContainer>& OutContainersForInstallation) const;
	FIoStatus							GetContainersAndPackagesForInstall(
											FStringView MountId,
											const TArray<FString>& TagSets,
											const TArray<FPackageId>& PackageIds,
											const TArray<FPackageId>& ExcludedPackageIds,
											TSet<FSharedOnDemandContainer>& OutContainersForInstallation,
											TSet<FPackageId>& OutPackageIdsToInstall) const;
	FIoStatus							InitializeInstallCache(FOnDemandInstallCacheConfig& OnDemandInstallCacheConfig);
	void								TryEnterTickLoop();
	void								TickLoop();
	bool								Tick();
	void								EnqueueMountRequest(FOnDemandMountArgs&& Args, FOnDemandMountCompleted&& OnCompleted);
	FIoStatus							ProcessMountRequest(FMountRequest& MountRequest);
	void								CompleteMountRequest(FMountRequest& MountRequest, FOnDemandMountResult&& MountResult);
	void								OnEncryptionKeyAdded(const FGuid& Id, const FAES::FAESKey& Key);
	void								OnHostGroupRegistered(const FName& HostGroup);
	static FIoStatus					CreateContainersFromToc(
											FOnDemandMountArgs& MountArgs,
											TConstArrayView<FIoContainerId> Existing,
											TArray<FSharedOnDemandContainer>& Out);
	static FIoStatus					SetupHostGroup(const FSharedOnDemandContainer& Container, const FOnDemandMountArgs& MountArgs);

#if !UE_BUILD_SHIPPING
	TUniquePtr<FOnDemandDebugCommands>		DebugCommands;
#endif // !UE_BUILD_SHIPPING

	TUniquePtr<FOnDemandContentInstaller>	Installer;
	FSharedInstallCache						InstallCache;
	FSharedPackageStoreBackend				PackageStoreBackend;
	FSharedHttpIoBackend					HttpIoBackend;
	TUniquePtr<IDiskCacheGovernor>			DiskCacheGovernor;

	FDelegateHandle							OnMountPakHandle;
	FDelegateHandle							OnServerPostForkHandle;
	TArray<FSharedOnDemandContainer>		Containers;
	mutable UE::FSharedMutex				ContainerMutex;

	TArray<FSharedMountRequest>				MountRequests;
	UE::FMutex								RequestMutex;

	EOnDemandStreamingOptions				StreamingOptions = EOnDemandStreamingOptions::Default;
	bool									bTicking = false;
	bool									bTickRequested = false;
	TFuture<void>							TickFuture;
	FSharedOnDemandDevelopmentExtension		DevExt;
};

} // namespace UE::IoStore

////////////////////////////////////////////////////////////////////////////////
FStringBuilderBase& operator<<(FStringBuilderBase& Sb, UE::IoStore::EOnDemandContainerFlags Flags);
FString LexToString(UE::IoStore::EOnDemandContainerFlags Flags);

