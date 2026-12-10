// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IoStoreAssetMetadataRegistry.h"
#include "HAL/PlatformTime.h"
#include "Logging/LogMacros.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeRWLock.h"

DEFINE_LOG_CATEGORY_STATIC(LogIoStoreRegistry, Log, All);

static FAutoConsoleCommand GDumpIoStoreRegistryCmd(
	TEXT("IoStore.DumpAssetMetadataRegistry"),
	TEXT("Dumps the current state of the IoStore asset metadata registry"),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		using namespace UE::IoStore;
		FIoStoreAssetMetadataRegistry& Registry = FIoStoreAssetMetadataRegistry::Get();
		const int32 Count = Registry.GetEntryCount();
		UE_LOG(LogIoStoreRegistry, Display, TEXT("=== IoStore Asset Metadata Registry ==="));
		UE_LOG(LogIoStoreRegistry, Display, TEXT("Total entries: %d"), Count);

		if (Count == 0)
		{
			UE_LOG(LogIoStoreRegistry, Display, TEXT("Registry is empty - no chunks registered yet"));
			return;
		}

		TArray<FIoStoreAssetMetadataRegistry::FRecentEntry> Entries = Registry.GetRecentEntries(20);

		UE_LOG(LogIoStoreRegistry, Display, TEXT(""));
		UE_LOG(LogIoStoreRegistry, Display, TEXT("Recent Entries (top %d):"), Entries.Num());
		for (int32 i = 0; i < Entries.Num(); ++i)
		{
			const FIoStoreAssetMetadataRegistry::FRecentEntry& Entry = Entries[i];
			TStringBuilder<256> Line;
			Line.Appendf(TEXT("  [%d] ChunkId=%s"), i + 1, *LexToString(Entry.ChunkId));
			for (const TPair<FName, FIoStorePriorityValue>& KV : Entry.Values)
			{
				if (const double* Num = KV.Value.TryGet<double>())
				{
					Line.Appendf(TEXT(" %s=%.2f"), *KV.Key.ToString(), *Num);
				}
				else if (const FName* Name = KV.Value.TryGet<FName>())
				{
					Line.Appendf(TEXT(" %s=%s"), *KV.Key.ToString(), *Name->ToString());
				}
			}
			UE_LOG(LogIoStoreRegistry, Display, TEXT("%s"), Line.ToString());
		}
	})
);

namespace UE::IoStore
{

void FIoStoreAssetMetadataRegistry::SetMetadata(const FIoChunkId& ChunkId, FName Key, double Value)
{
	FRWScopeLock WriteLock(RegistryLock, SLT_Write);
	FChunkMetadata& Entry = ChunkMetadataMap.FindOrAdd(ChunkId);
	Entry.Values.Add(Key, MakePriorityValueNumber(Value));
	Entry.LastUpdateTime = FPlatformTime::Seconds();
}

void FIoStoreAssetMetadataRegistry::SetMetadata(const FIoChunkId& ChunkId, FName Key, FName Value)
{
	FRWScopeLock WriteLock(RegistryLock, SLT_Write);
	FChunkMetadata& Entry = ChunkMetadataMap.FindOrAdd(ChunkId);
	Entry.Values.Add(Key, MakePriorityValueFName(Value));
	Entry.LastUpdateTime = FPlatformTime::Seconds();
}

void FIoStoreAssetMetadataRegistry::SetMetadataBatch(const FIoChunkId& ChunkId, TConstArrayView<TPair<FName, FIoStorePriorityValue>> Values)
{
	FRWScopeLock WriteLock(RegistryLock, SLT_Write);
	FChunkMetadata& Entry = ChunkMetadataMap.FindOrAdd(ChunkId);
	for (const TPair<FName, FIoStorePriorityValue>& KV : Values)
	{
		if (!KV.Key.IsNone())
		{
			Entry.Values.Add(KV.Key, KV.Value);
		}
	}
	Entry.LastUpdateTime = FPlatformTime::Seconds();
}

bool FIoStoreAssetMetadataRegistry::GetMetadata(const FIoChunkId& ChunkId, TMap<FName, FIoStorePriorityValue>& OutValues) const
{
	FRWScopeLock ReadLock(RegistryLock, SLT_ReadOnly);
	if (const FChunkMetadata* Found = ChunkMetadataMap.Find(ChunkId))
	{
		OutValues = Found->Values;
		return true;
	}
	return false;
}

void FIoStoreAssetMetadataRegistry::RemoveChunk(const FIoChunkId& ChunkId)
{
	FRWScopeLock WriteLock(RegistryLock, SLT_Write);
	ChunkMetadataMap.Remove(ChunkId);
}

int32 FIoStoreAssetMetadataRegistry::PurgeStaleEntries(double MaxAgeSeconds)
{
	FRWScopeLock WriteLock(RegistryLock, SLT_Write);
	const double CurrentTime = FPlatformTime::Seconds();
	int32 NumPurged = 0;
	for (auto It = ChunkMetadataMap.CreateIterator(); It; ++It)
	{
		if ((CurrentTime - It.Value().LastUpdateTime) > MaxAgeSeconds)
		{
			It.RemoveCurrent();
			++NumPurged;
		}
	}
	if (NumPurged > 0)
	{
		UE_LOG(LogIoStoreRegistry, Log, TEXT("Purged %d stale entries from registry"), NumPurged);
	}
	return NumPurged;
}

int32 FIoStoreAssetMetadataRegistry::GetEntryCount() const
{
	FRWScopeLock ReadLock(RegistryLock, SLT_ReadOnly);
	return ChunkMetadataMap.Num();
}

void FIoStoreAssetMetadataRegistry::Clear()
{
	FRWScopeLock WriteLock(RegistryLock, SLT_Write);
	ChunkMetadataMap.Empty();
}

FIoStoreAssetMetadataRegistry& FIoStoreAssetMetadataRegistry::Get()
{
	static FIoStoreAssetMetadataRegistry Instance;
	return Instance;
}

TArray<FIoStoreAssetMetadataRegistry::FRecentEntry> FIoStoreAssetMetadataRegistry::GetRecentEntries(int32 MaxEntries) const
{
	FRWScopeLock ReadLock(RegistryLock, SLT_ReadOnly);
	TArray<FRecentEntry> Entries;
	Entries.Reserve(ChunkMetadataMap.Num());
	for (const TPair<FIoChunkId, FChunkMetadata>& Pair : ChunkMetadataMap)
	{
		FRecentEntry& Out = Entries.AddDefaulted_GetRef();
		Out.ChunkId = Pair.Key;
		Out.Values = Pair.Value.Values;
		Out.LastUpdateTime = Pair.Value.LastUpdateTime;
	}
	Entries.Sort([](const FRecentEntry& A, const FRecentEntry& B)
	{
		return A.LastUpdateTime > B.LastUpdateTime;
	});
	if (MaxEntries > 0 && Entries.Num() > MaxEntries)
	{
		Entries.SetNum(MaxEntries);
	}
	return Entries;
}

} // namespace UE::IoStore
