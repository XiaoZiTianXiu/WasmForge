// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OnDemandPackageStoreBackend.h"

#include "Algo/Accumulate.h"
#include "Algo/Find.h"
#include "Async/Mutex.h"
#include "Async/SharedMutex.h"
#include "Async/UniqueLock.h"
#include "CoreGlobals.h"
#include "IO/IoChunkId.h"
#include "IO/IoContainerHeader.h"
#include "IO/IoStoreOnDemand.h"
#include "IO/PackageId.h"
#include "Internationalization/PackageLocalizationManager.h"
#include "Logging/StructuredLog.h"
#include "OnDemandIoStore.h"
#include "OnDemandMisc.h"

#if !UE_BUILD_SHIPPING
#include "IO/OnDemandDevelopmentExtension.h"
#endif

namespace UE::IoStore
{

///////////////////////////////////////////////////////////////////////////////
class FOnDemandPackageStoreBackend final
	: public IOnDemandPackageStoreBackend
{
	using FSoftPackageReferenceMap = TMap<FPackageId, const FFilePackageStoreEntrySoftReferences*>;

	struct FOnDemandPackageStoreEntry
	{
		int32 PackageEntryIndex	= INDEX_NONE;
		int32 ChunkEntryIndex	= INDEX_NONE;
	};

	using FSharedBackendContext = TSharedPtr<const FPackageStoreBackendContext>;
	using FEntryMap				= TMap<FPackageId, FOnDemandPackageStoreEntry>;
	using FRedirect				= TTuple<FName, FPackageId>;
	using FLocalizedMap			= TMap<FPackageId, FName>;
	using FRedirectMap			= TMap<FPackageId, FRedirect>;

	struct FContainer
	{
		FSharedOnDemandContainer	Container;
		FEntryMap					EntryMap;
		FLocalizedMap				LocalizedMap;
		FRedirectMap				RedirectMap;
		FSoftPackageReferenceMap	SoftRefs;
	};

public:
						FOnDemandPackageStoreBackend(TWeakPtr<FOnDemandIoStore> OnDemandIoStore);
						virtual ~FOnDemandPackageStoreBackend ();

	virtual void		NeedsUpdate() override;
	virtual void		OnMounted(TSharedRef<const FPackageStoreBackendContext> Context) override;
	virtual void		BeginRead() override;
	virtual void		EndRead() override;

	virtual bool		GetPackageRedirectInfo(
							FPackageId PackageId,
							FName& OutSourcePackageName,
							FPackageId& OutRedirectedToPackageId) override;

	virtual EPackageStoreEntryStatus GetPackageStoreEntry(
							FPackageId PackageId,
							FName PackageName,
							FPackageStoreEntry& OutPackageStoreEntry) override;
	virtual EPackageStoreEntryStatus GetPackageStoreEntryInternal(
							FPackageId PackageId,
							FPackageStoreEntry& OutPackageStoreEntry) override;
	virtual TConstArrayView<uint32> GetSoftReferences(FPackageId PackageId, TConstArrayView<FPackageId>& OutPackageIds) override;

private:
	const FOnDemandPackageStoreEntry* FindPackageEntry(
							const FPackageId& PackageId,
							FPackageStoreEntry& OutPackageStoreEntry,
							bool* bIsReferenced = nullptr) const;
	void				UpdateLookupTables(const TArray<FSharedOnDemandContainer>& MountedContainers);

	TWeakPtr<FOnDemandIoStore>	OnDemandIoStore;
	TArray<FContainer>			Containers;
	UE::FSharedMutex			EntriesMutex;
	UE::FMutex					UpdateMutex;
	std::atomic<bool>			bNeedsUpdate{false};
};

///////////////////////////////////////////////////////////////////////////////
FOnDemandPackageStoreBackend::FOnDemandPackageStoreBackend(TWeakPtr<FOnDemandIoStore> OnDemandIoStore)
	: OnDemandIoStore(MoveTemp(OnDemandIoStore))
{
}

FOnDemandPackageStoreBackend::~FOnDemandPackageStoreBackend()
{
}

void FOnDemandPackageStoreBackend::NeedsUpdate()
{
	bNeedsUpdate.store(true, std::memory_order_relaxed);
}

void FOnDemandPackageStoreBackend::OnMounted(TSharedRef<const FPackageStoreBackendContext> Context)
{
}

void FOnDemandPackageStoreBackend::BeginRead()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FOnDemandPackageStoreBackend::BeginRead);

	if (bNeedsUpdate.load(std::memory_order_relaxed))
	{
		TUniqueLock UpdateLock(UpdateMutex);
		if (bNeedsUpdate.load(std::memory_order_relaxed))
		{
			bNeedsUpdate.store(false, std::memory_order_relaxed);
			TArray<FSharedOnDemandContainer> MountedContainers;
			if (TSharedPtr<FOnDemandIoStore> Pinned = OnDemandIoStore.Pin(); Pinned.IsValid())
			{
				const EOnDemandContainerFlags Flags = IsPackageStreamingEnabled()
					? EOnDemandContainerFlags::StreamOnDemand | EOnDemandContainerFlags::InstallOnDemand
					: EOnDemandContainerFlags::InstallOnDemand;
				MountedContainers = Pinned->GetMountedContainers(Flags);
			}

			TUniqueLock Lock(EntriesMutex);
			UpdateLookupTables(MountedContainers);
		}
	}

	EntriesMutex.LockShared();
}

void FOnDemandPackageStoreBackend::EndRead()
{
	EntriesMutex.UnlockShared();
}

EPackageStoreEntryStatus FOnDemandPackageStoreBackend::GetPackageStoreEntry(
	FPackageId PackageId,
	FName PackageName,
	FPackageStoreEntry& OutPackageStoreEntry)
{
	bool bIsReferenced = false;
	const FOnDemandPackageStoreEntry* PackageEntry = FindPackageEntry(PackageId, OutPackageStoreEntry, &bIsReferenced);
	if (PackageEntry == nullptr)
	{
		return EPackageStoreEntryStatus::Missing;
	}

	if (bIsReferenced || IsPackageStreamingEnabled())
	{
		return EPackageStoreEntryStatus::Ok;
	}

	// An on-demand package is found but not referenced -> NotInstalled (surfaces as
	// StreamableManager::AsyncLoadNotInstalled). This gates on the pin, not on whether
	// the bytes are resident in the install cache. For why a resident/just-installed
	// package can still land here, and how this relates to a request's download context,
	// see OnDemandReferenceModel.md in this directory.
	EPackageStoreEntryStatus EntryStatus = EPackageStoreEntryStatus::NotInstalled;
#if !UE_BUILD_SHIPPING
	if (TSharedPtr<FOnDemandIoStore> Pinned = OnDemandIoStore.Pin(); Pinned.IsValid())
	{
		if (IOnDemandDevelopmentExtension* Ext = Pinned->TryGetDevelopmentExtension())
		{
			if (PackageName.IsNone())
			{
				TUtf8StringBuilder<128> Filename;
				TStringBuilder<128> Sb;

				if (FStringView PackageNameView =
					TryConvertChunkIdToPackageName(CreatePackageDataChunkId(PackageId), Filename, Sb);
					PackageNameView.IsEmpty() == false)
				{
					PackageName = FName(PackageNameView);
				}
			}

			if (EPackageStoreEntryStatus Override = Ext->GetUnreferencedPackageStoreEntryStatus(
				PackageName,
				PackageId,
				OutPackageStoreEntry,
				IsDevModeEnabled()); Override == EPackageStoreEntryStatus::Missing)
			{
				EntryStatus = Override;
			}
		}
	}
#endif
	return EntryStatus;
}

EPackageStoreEntryStatus FOnDemandPackageStoreBackend::GetPackageStoreEntryInternal(
	FPackageId PackageId,
	FPackageStoreEntry& OutPackageStoreEntry)
{
	if (const FOnDemandPackageStoreEntry* PackageEntry = FindPackageEntry(PackageId, OutPackageStoreEntry))
	{
		return EPackageStoreEntryStatus::Ok;
	}

	return EPackageStoreEntryStatus::Missing;
}

bool FOnDemandPackageStoreBackend::GetPackageRedirectInfo(
	FPackageId PackageId,
	FName& OutSourcePackageName,
	FPackageId& OutRedirectedToPackageId)
{
	for (const FContainer& Container : Containers)
	{
		if (const FRedirect* Redirect = Container.RedirectMap.Find(PackageId))
		{
			OutSourcePackageName		= Redirect->Key;
			OutRedirectedToPackageId	= Redirect->Value;
			return true;
		}

		if (const FName* SourcePkgName = Container.LocalizedMap.Find(PackageId))
		{
			const FName LocalizedPkgName = FPackageLocalizationManager::Get().FindLocalizedPackageName(*SourcePkgName);
			if (LocalizedPkgName.IsNone() == false)
			{
				const FPackageId LocalizedPkgId = FPackageId::FromName(LocalizedPkgName);
				if (Container.EntryMap.Find(LocalizedPkgId))
				{
					OutSourcePackageName		= *SourcePkgName;
					OutRedirectedToPackageId	= LocalizedPkgId;
					return true;
				}
			}
		}
	}

	return false;
}

TConstArrayView<uint32> FOnDemandPackageStoreBackend::GetSoftReferences(FPackageId PackageId, TConstArrayView<FPackageId>& OutPackageIds) 
{
	for (const FContainer& Container : Containers)
	{
		if (const FFilePackageStoreEntrySoftReferences* SoftRefs = Container.SoftRefs.FindRef(PackageId))
		{
			OutPackageIds = Container.Container->Header->SoftPackageReferences.PackageIds;
			return TConstArrayView<uint32>(SoftRefs->Indices.Data(), SoftRefs->Indices.Num());
		}
	}
	return TConstArrayView<uint32>();
}

const FOnDemandPackageStoreBackend::FOnDemandPackageStoreEntry* FOnDemandPackageStoreBackend::FindPackageEntry(
	const FPackageId& PackageId,
	FPackageStoreEntry& OutPackageStoreEntry,
	bool* bIsReferenced) const
{
	for (const FContainer& Container : Containers)
	{
		if (const FOnDemandPackageStoreEntry* PackageEntry = Container.EntryMap.Find(PackageId))
		{
			const FIoContainerHeader& ContainerHeader			= *Container.Container->Header;
			const FFilePackageStoreEntry* PackageStoreEntries	= reinterpret_cast<const FFilePackageStoreEntry*>(ContainerHeader.StoreEntries.GetData());
			const FFilePackageStoreEntry& PackageStoreEntry		= *(PackageStoreEntries + PackageEntry->PackageEntryIndex);

			OutPackageStoreEntry.ImportedPackageIds =
				MakeArrayView(PackageStoreEntry.ImportedPackages.Data(), PackageStoreEntry.ImportedPackages.Num());
			OutPackageStoreEntry.ShaderMapHashes =
				MakeArrayView(PackageStoreEntry.ShaderMapHashes.Data(), PackageStoreEntry.ShaderMapHashes.Num());

			if (bIsReferenced != nullptr)
			{
				*bIsReferenced = Container.Container->IsReferenced(PackageEntry->ChunkEntryIndex);
			}

			return PackageEntry;
		}
	}
	
	return nullptr;
}

void FOnDemandPackageStoreBackend::UpdateLookupTables(const TArray<FSharedOnDemandContainer>& MountedContainers)
{
	check(EntriesMutex.IsLocked());
	Containers.Empty(MountedContainers.Num());

	for (int32 ContainerIdx = 0; const FSharedOnDemandContainer& MountedContainer : MountedContainers)
	{
		FContainer& Container			= Containers.AddDefaulted_GetRef();
		Container.Container				= MountedContainer;
		FEntryMap& EntryMap				= Container.EntryMap;
		const FIoContainerHeader& Hdr	= *MountedContainer->Header;
	
		EntryMap.Reserve(Hdr.PackageIds.Num());

		TConstArrayView<FFilePackageStoreEntry> Entries(
			reinterpret_cast<const FFilePackageStoreEntry*>(Hdr.StoreEntries.GetData()),
			Hdr.PackageIds.Num());

		TConstArrayView<FFilePackageStoreEntrySoftReferences> AllSoftReferences;
		if (Hdr.SoftPackageReferences.bContainsSoftPackageReferences)
		{
			AllSoftReferences = MakeArrayView<const FFilePackageStoreEntrySoftReferences>(
				reinterpret_cast<const FFilePackageStoreEntrySoftReferences*>(Hdr.SoftPackageReferences.PackageIndices.GetData()),
				Hdr.PackageIds.Num());
			Container.SoftRefs.Reserve(Hdr.PackageIds.Num());
		}

		for (int32 EntryIdx = 0; const FFilePackageStoreEntry& Entry : Entries)
		{
			const FPackageId PkgId = Hdr.PackageIds[EntryIdx];
			const FIoChunkId PkgChunkId = CreatePackageDataChunkId(PkgId);
			const int32 PkgChunkIdx = MountedContainer->FindChunkEntryIndex(PkgChunkId);
			check(PkgChunkIdx != INDEX_NONE);

			EntryMap.Add(PkgId, FOnDemandPackageStoreEntry
			{
				.PackageEntryIndex	= EntryIdx,
				.ChunkEntryIndex	= PkgChunkIdx
			});

			if (AllSoftReferences.IsEmpty() == false)
			{
				const FFilePackageStoreEntrySoftReferences& SoftRefs = AllSoftReferences[EntryIdx];
				if (SoftRefs.Indices.Num() > 0)
				{
					Container.SoftRefs.Add(PkgId, &SoftRefs);
				}
			}
			++EntryIdx;
		}
		EntryMap.Shrink();
		Container.SoftRefs.Shrink();

		FLocalizedMap& LocalizedMap = Container.LocalizedMap;
		for (const FIoContainerHeaderLocalizedPackage& Localized : Hdr.LocalizedPackages)
		{
			FName& SourcePackageName = LocalizedMap.FindOrAdd(Localized.SourcePackageId);
			if (SourcePackageName.IsNone())
			{
				FDisplayNameEntryId NameEntry = Hdr.RedirectsNameMap[Localized.SourcePackageName.GetIndex()];
				SourcePackageName = NameEntry.ToName(Localized.SourcePackageName.GetNumber());
			}
		}
		LocalizedMap.Shrink();

		FRedirectMap& RedirectMap = Container.RedirectMap;
		for (const FIoContainerHeaderPackageRedirect& Redirect : Hdr.PackageRedirects)
		{
			FRedirect& RedirectEntry = RedirectMap.FindOrAdd(Redirect.SourcePackageId);
			FName& SourcePackageName = RedirectEntry.Key;
			if (SourcePackageName.IsNone())
			{
				FDisplayNameEntryId NameEntry = Hdr.RedirectsNameMap[Redirect.SourcePackageName.GetIndex()];
				SourcePackageName = NameEntry.ToName(Redirect.SourcePackageName.GetNumber());
				RedirectEntry.Value = Redirect.TargetPackageId;
			}
		}
		RedirectMap.Shrink();

		++ContainerIdx;
	}
}

///////////////////////////////////////////////////////////////////////////////
TSharedPtr<IOnDemandPackageStoreBackend> MakeOnDemandPackageStoreBackend(TWeakPtr<FOnDemandIoStore> OnDemandIoStore)
{
	return MakeShared<FOnDemandPackageStoreBackend>(MoveTemp(OnDemandIoStore));
}

} // UE::IoStore
