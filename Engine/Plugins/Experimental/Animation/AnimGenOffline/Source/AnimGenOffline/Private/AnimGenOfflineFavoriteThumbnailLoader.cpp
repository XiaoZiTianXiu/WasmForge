// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineFavoriteThumbnailLoader.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "Async/AsyncWork.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Engine/Texture2D.h"
#include "Hash/xxhash.h"
#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/DateTime.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/QueuedThreadPool.h"
#include "Misc/ScopeLock.h"
#include "Modules/ModuleManager.h"
#include "ObjectTools.h"
#include "Serialization/Archive.h"
#include "ThumbnailExternalCache.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::AnimGenOffline
{
	namespace FavoriteThumbnailLoader
	{
		constexpr int32 MaxConcurrentLoads = 8;
		constexpr int32 MaxCachedThumbnails = 128;
		constexpr int32 MaxThumbnailDimension = 4096;
		constexpr int32 MaxCompressedBytes = 64 * 1024 * 1024;

		struct FExternalCacheIndex
		{
			int64 FileSize = -1;
			FDateTime Timestamp;
			TMap<FName, int64> Offsets;
		};

		FCriticalSection ExternalCacheLock;
		TMap<FString, FExternalCacheIndex> ExternalCacheIndexes;
		bool bShuttingDown = false;

		struct FCachedThumbnailEntry
		{
			TArray<FName, TInlineAllocator<3>> SourceNames;
			TArray<uint64, TInlineAllocator<3>> SourceSignatures;
			int32 SourceIndex = INDEX_NONE;
			TStrongObjectPtr<UTexture2D> Texture;
			uint64 LastUseSerial = 0;
		};

		// Game thread only. Few enough entries that a linear search over the ordered source names is cheap.
		TArray<FCachedThumbnailEntry> CachedThumbnails;
		uint64 CacheUseSerial = 0;

		FCachedThumbnailEntry* FindCachedThumbnailEntry(TConstArrayView<FName> SourceNames)
		{
			for (FCachedThumbnailEntry& Entry : CachedThumbnails)
			{
				if (Entry.SourceNames.Num() != SourceNames.Num())
				{
					continue;
				}
				bool bSameSources = true;
				for (int32 NameIndex = 0; NameIndex < SourceNames.Num() && bSameSources; ++NameIndex)
				{
					bSameSources = Entry.SourceNames[NameIndex] == SourceNames[NameIndex];
				}
				if (bSameSources)
				{
					return &Entry;
				}
			}
			return nullptr;
		}

		void HashFileStat(FXxHash64Builder& Builder, const FString& Filename)
		{
			const FFileStatData StatData = IFileManager::Get().GetStatData(*Filename);
			const int64 FileSize = StatData.bIsValid ? StatData.FileSize : -1;
			const int64 ModificationTicks = StatData.bIsValid ? StatData.ModificationTime.GetTicks() : 0;
			Builder.Update(&FileSize, sizeof(FileSize));
			Builder.Update(&ModificationTicks, sizeof(ModificationTicks));
		}

		FName GetObjectPath(FName FullName)
		{
			const FString Name = FullName.ToString();
			int32 SpaceIndex = INDEX_NONE;
			return FName(*(Name.FindChar(' ', SpaceIndex) ? Name.Mid(SpaceIndex + 1) : Name));
		}

		bool LoadExternalThumbnail(const FAnimGenOfflineFavoriteThumbnailSource& Source, const FString& CacheFilename, FObjectThumbnail& OutThumbnail)
		{
			if (CacheFilename.IsEmpty())
			{
				return false;
			}
			TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*CacheFilename));
			if (!Reader)
			{
				return false;
			}
			Reader->ArMaxSerializeSize = MaxCompressedBytes;
			const int64 FileSize = Reader->TotalSize();
			const FDateTime Timestamp = IFileManager::Get().GetTimeStamp(*CacheFilename);
			int64 ThumbnailOffset = -1;
			{
				FScopeLock Lock(&ExternalCacheLock);
				FExternalCacheIndex& Index = ExternalCacheIndexes.FindOrAdd(CacheFilename);
				if (Index.FileSize != FileSize || Index.Timestamp != Timestamp)
				{
					Index.Offsets.Reset();
					Index.FileSize = FileSize;
					Index.Timestamp = Timestamp;
					FThumbnailExternalCache::FThumbnailExternalCacheHeader Header;
					Header.Serialize(*Reader);
					if (Reader->IsError() || Header.HeaderId != 0x424d5548545f4555 || Header.Version > 1 ||
						Header.ThumbnailTableOffset < Reader->Tell() || Header.ThumbnailTableOffset > FileSize - static_cast<int64>(sizeof(int64)))
					{
						return false;
					}
					Reader->Seek(Header.ThumbnailTableOffset);
					int64 NumEntries = 0;
					*Reader << NumEntries;
					if (Reader->IsError() || NumEntries < 0 || NumEntries > 1000000 ||
						NumEntries > (FileSize - Reader->Tell()) / static_cast<int64>(sizeof(int32) + sizeof(int64)))
					{
						return false;
					}
					Index.Offsets.Reserve(static_cast<int32>(NumEntries));
					for (int64 EntryIndex = 0; EntryIndex < NumEntries; ++EntryIndex)
					{
						FString FullName;
						int64 Offset = 0;
						*Reader << FullName << Offset;
						if (Reader->IsError() || Offset < 0 || Offset > Header.ThumbnailTableOffset - 12)
						{
							Index.Offsets.Reset();
							return false;
						}
						Index.Offsets.Add(GetObjectPath(FName(*FullName)), Offset);
					}
				}
				const int64* Offset = Index.Offsets.Find(GetObjectPath(Source.AssetFullName));
				if (Offset)
				{
					ThumbnailOffset = *Offset;
				}
			}
			if (ThumbnailOffset < 0 || ThumbnailOffset > FileSize - 12)
			{
				return false;
			}
			Reader->Seek(ThumbnailOffset);
			int32 Width = 0;
			int32 Height = 0;
			int32 NumCompressedBytes = 0;
			*Reader << Width << Height << NumCompressedBytes;
			if (Reader->IsError() || Width <= 0 || Width > MaxThumbnailDimension || Height == 0 ||
				static_cast<int64>(Height) < -MaxThumbnailDimension || Height > MaxThumbnailDimension ||
				NumCompressedBytes <= 0 || NumCompressedBytes > MaxCompressedBytes || NumCompressedBytes > FileSize - Reader->Tell())
			{
				return false;
			}
			Reader->Seek(ThumbnailOffset);
			OutThumbnail.Serialize(*Reader);
			return !Reader->IsError();
		}

		bool DecodeThumbnail(FObjectThumbnail& Thumbnail)
		{
			const int32 Width = Thumbnail.GetImageWidth();
			const int32 Height = Thumbnail.GetImageHeight();
			if (Width <= 0 || Width > MaxThumbnailDimension || Height <= 0 || Height > MaxThumbnailDimension)
			{
				return false;
			}
			if (Thumbnail.AccessImageData().IsEmpty())
			{
				const TArray<uint8>& CompressedData = Thumbnail.AccessCompressedImageData();
				if (CompressedData.IsEmpty() || CompressedData.Num() > MaxCompressedBytes)
				{
					return false;
				}
				IImageWrapperModule& ImageWrapperModule = FModuleManager::GetModuleChecked<IImageWrapperModule>("ImageWrapper");
				const EImageFormat Format = ImageWrapperModule.DetectImageFormat(CompressedData.GetData(), CompressedData.Num());
				if (Format != EImageFormat::PNG && Format != EImageFormat::JPEG)
				{
					return false;
				}
				const TSharedPtr<IImageWrapper> Wrapper = ImageWrapperModule.CreateImageWrapper(Format);
				if (!Wrapper || !Wrapper->SetCompressed(CompressedData.GetData(), CompressedData.Num()) ||
					Wrapper->GetWidth() != Width || Wrapper->GetHeight() != Height ||
					!Wrapper->GetRaw(ERGBFormat::RGBA, 8, Thumbnail.AccessImageData()))
				{
					return false;
				}
			}
			return Thumbnail.AccessImageData().Num() == static_cast<int64>(Width) * Height * 4;
		}

		class FLoadThumbnailTask : public FNonAbandonableTask
		{
		public:
			FLoadThumbnailTask(TArray<FAnimGenOfflineFavoriteThumbnailSource>&& InSources,
				const TSharedRef<FAnimGenOfflineFavoriteThumbnailRequest, ESPMode::ThreadSafe>& InRequest)
				: Sources(MoveTemp(InSources)), Request(InRequest)
			{
			}

			void DoWork()
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_FavoriteThumbnailWorker);
				TRACE_BOOKMARK(TEXT("AnimGenOffline Thumbnail started Request=%p"), &Request.Get());
				Request->StartedSeconds = FPlatformTime::Seconds();
				Request->SourceSignatures.Reserve(Sources.Num());
				for (int32 SourceIndex = 0; SourceIndex < Sources.Num(); ++SourceIndex)
				{
					FAnimGenOfflineFavoriteThumbnailSource& Source = Sources[SourceIndex];
					if (Request->bCanceled.Load())
					{
						break;
					}
					// Taken before the read, so a change racing the read leaves a stale fingerprint rather than a stale image.
					Request->SourceSignatures.Add(GetFavoriteThumbnailSourceSignature(Source));
					if (DecodeThumbnail(Source.CachedThumbnail))
					{
						Request->Thumbnail = MoveTemp(Source.CachedThumbnail);
						Request->SourceIndex = SourceIndex;
						break;
					}
					FThumbnailMap Thumbnails;
					TSet<FName> FullNames;
					FullNames.Add(Source.AssetFullName);
					if (!Source.PackageFilename.IsEmpty())
					{
						ThumbnailTools::LoadThumbnailsFromPackageDirectly(Source.PackageFilename, FullNames,
							Thumbnails, Source.PackageFilename);
					}
					FObjectThumbnail* Thumbnail = Thumbnails.Find(Source.AssetFullName);
					if (Thumbnail && DecodeThumbnail(*Thumbnail))
					{
						Request->Thumbnail = MoveTemp(*Thumbnail);
						Request->SourceIndex = SourceIndex;
						break;
					}
					for (const FString& CacheFilename : Source.ExternalCacheFilenames)
					{
						FObjectThumbnail ExternalThumbnail;
						if (!Request->bCanceled.Load() && LoadExternalThumbnail(Source, CacheFilename, ExternalThumbnail) && DecodeThumbnail(ExternalThumbnail))
						{
							Request->Thumbnail = MoveTemp(ExternalThumbnail);
							Request->SourceIndex = SourceIndex;
							break;
						}
					}
					if (Request->SourceIndex != INDEX_NONE)
					{
						break;
					}
				}
				TRACE_BOOKMARK(TEXT("AnimGenOffline Thumbnail returned Request=%p Canceled=%d"), &Request.Get(), Request->bCanceled.Load());
				Request->FinishedSeconds = FPlatformTime::Seconds();
				Request->bComplete.Store(true);
			}

			TStatId GetStatId() const
			{
				RETURN_QUICK_DECLARE_CYCLE_STAT(FLoadThumbnailTask, STATGROUP_ThreadPoolAsyncTasks);
			}

			TArray<FAnimGenOfflineFavoriteThumbnailSource> Sources;
			TSharedRef<FAnimGenOfflineFavoriteThumbnailRequest, ESPMode::ThreadSafe> Request;
		};

		struct FOwnedThumbnailTask
		{
			TSharedPtr<FAnimGenOfflineFavoriteThumbnailRequest, ESPMode::ThreadSafe> Request;
			TUniquePtr<FAsyncTask<FLoadThumbnailTask>> Task;
		};

		TArray<FOwnedThumbnailTask> Tasks;
	}

	bool CanStartFavoriteThumbnailLoad()
	{
		check(IsInGameThread());
		FavoriteThumbnailLoader::Tasks.RemoveAll([](const FavoriteThumbnailLoader::FOwnedThumbnailTask& Entry)
			{
				return Entry.Task && Entry.Task->IsDone();
			});
		return !FavoriteThumbnailLoader::bShuttingDown && FavoriteThumbnailLoader::Tasks.Num() < GetMaxConcurrentFavoriteThumbnailLoads();
	}

	int32 GetMaxConcurrentFavoriteThumbnailLoads()
	{
		// The workers block on file reads, so leave at least half of a small pool to other engine work.
		const int32 NumPoolThreads = GThreadPool ? GThreadPool->GetNumThreads() : 0;
		return FMath::Clamp(NumPoolThreads / 2, 1, FavoriteThumbnailLoader::MaxConcurrentLoads);
	}

	TSharedPtr<FAnimGenOfflineFavoriteThumbnailRequest, ESPMode::ThreadSafe> LoadFavoriteThumbnailAsync(
		TArray<FAnimGenOfflineFavoriteThumbnailSource>&& Sources)
	{
		if (!CanStartFavoriteThumbnailLoad())
		{
			return nullptr;
		}
		FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
		const TSharedRef<FAnimGenOfflineFavoriteThumbnailRequest, ESPMode::ThreadSafe> Request =
			MakeShared<FAnimGenOfflineFavoriteThumbnailRequest, ESPMode::ThreadSafe>();
		Request->SourceNames.Reserve(Sources.Num());
		for (const FAnimGenOfflineFavoriteThumbnailSource& Source : Sources)
		{
			Request->SourceNames.Add(Source.AssetFullName);
		}
		TUniquePtr<FAsyncTask<FavoriteThumbnailLoader::FLoadThumbnailTask>> Task =
			MakeUnique<FAsyncTask<FavoriteThumbnailLoader::FLoadThumbnailTask>>(MoveTemp(Sources), Request);
		TRACE_BOOKMARK(TEXT("AnimGenOffline Thumbnail queued Request=%p"), &Request.Get());
		Request->QueuedSeconds = FPlatformTime::Seconds();
		Task->StartBackgroundTask(GThreadPool, EQueuedWorkPriority::High);
		FavoriteThumbnailLoader::FOwnedThumbnailTask& Entry = FavoriteThumbnailLoader::Tasks.AddDefaulted_GetRef();
		Entry.Request = Request;
		Entry.Task = MoveTemp(Task);
		return Request;
	}

	uint64 GetFavoriteThumbnailSourceSignature(FAnimGenOfflineFavoriteThumbnailSource& Source)
	{
		FXxHash64Builder Builder;
		// Hash the same bytes DecodeThumbnail reads, which prefers raw pixels over compressed data.
		const TArray<uint8>& RawData = Source.CachedThumbnail.AccessImageData();
		const TArray<uint8>& ImageData = RawData.IsEmpty() ? Source.CachedThumbnail.AccessCompressedImageData() : RawData;
		const int32 Dimensions[] = { Source.CachedThumbnail.GetImageWidth(), Source.CachedThumbnail.GetImageHeight(), ImageData.Num() };
		Builder.Update(Dimensions, sizeof(Dimensions));
		Builder.Update(ImageData.GetData(), ImageData.Num());
		if (!Source.PackageFilename.IsEmpty())
		{
			FavoriteThumbnailLoader::HashFileStat(Builder, Source.PackageFilename);
		}
		for (const FString& CacheFilename : Source.ExternalCacheFilenames)
		{
			FavoriteThumbnailLoader::HashFileStat(Builder, CacheFilename);
		}
		return Builder.Finalize().Hash;
	}

	FAnimGenOfflineCachedFavoriteThumbnail FindCachedFavoriteThumbnail(TArrayView<FAnimGenOfflineFavoriteThumbnailSource> Sources)
	{
		check(IsInGameThread());
		FAnimGenOfflineCachedFavoriteThumbnail Result;
		TArray<FName, TInlineAllocator<3>> SourceNames;
		SourceNames.Reserve(Sources.Num());
		for (const FAnimGenOfflineFavoriteThumbnailSource& Source : Sources)
		{
			SourceNames.Add(Source.AssetFullName);
		}
		FavoriteThumbnailLoader::FCachedThumbnailEntry* Entry = FavoriteThumbnailLoader::FindCachedThumbnailEntry(SourceNames);
		if (!Entry)
		{
			return Result;
		}
		const bool bHasImage = Entry->SourceIndex != INDEX_NONE;
		if (bHasImage && !Entry->Texture)
		{
			return Result;
		}
		const int32 NumCheckedSources = bHasImage ? Entry->SourceIndex + 1 : Sources.Num();
		if (Entry->SourceSignatures.Num() < NumCheckedSources)
		{
			return Result;
		}
		for (int32 SourceIndex = 0; SourceIndex < NumCheckedSources; ++SourceIndex)
		{
			if (GetFavoriteThumbnailSourceSignature(Sources[SourceIndex]) != Entry->SourceSignatures[SourceIndex])
			{
				return Result;
			}
		}
		Entry->LastUseSerial = ++FavoriteThumbnailLoader::CacheUseSerial;
		Result.Texture = Entry->Texture.Get();
		Result.SourceIndex = Entry->SourceIndex;
		Result.bResolved = true;
		return Result;
	}

	void AddCachedFavoriteThumbnail(const FAnimGenOfflineFavoriteThumbnailRequest& Request, UTexture2D* Texture)
	{
		check(IsInGameThread());
		if (FavoriteThumbnailLoader::bShuttingDown || Request.bCanceled.Load() || !Request.bComplete.Load() || Request.SourceNames.IsEmpty())
		{
			return;
		}
		const bool bHasImage = Request.SourceIndex != INDEX_NONE;
		const int32 NumRequiredSignatures = bHasImage ? Request.SourceIndex + 1 : Request.SourceNames.Num();
		if ((bHasImage && !Texture) || Request.SourceSignatures.Num() < NumRequiredSignatures)
		{
			return;
		}
		TArray<FavoriteThumbnailLoader::FCachedThumbnailEntry>& CachedThumbnails = FavoriteThumbnailLoader::CachedThumbnails;
		FavoriteThumbnailLoader::FCachedThumbnailEntry* Entry = FavoriteThumbnailLoader::FindCachedThumbnailEntry(Request.SourceNames);
		if (!Entry)
		{
			if (CachedThumbnails.Num() >= FavoriteThumbnailLoader::MaxCachedThumbnails)
			{
				int32 OldestIndex = 0;
				for (int32 EntryIndex = 1; EntryIndex < CachedThumbnails.Num(); ++EntryIndex)
				{
					if (CachedThumbnails[EntryIndex].LastUseSerial < CachedThumbnails[OldestIndex].LastUseSerial)
					{
						OldestIndex = EntryIndex;
					}
				}
				CachedThumbnails.RemoveAtSwap(OldestIndex, EAllowShrinking::No);
			}
			Entry = &CachedThumbnails.AddDefaulted_GetRef();
			Entry->SourceNames.Append(Request.SourceNames);
		}
		Entry->SourceSignatures.Reset();
		Entry->SourceSignatures.Append(Request.SourceSignatures.GetData(), NumRequiredSignatures);
		Entry->SourceIndex = Request.SourceIndex;
		Entry->Texture.Reset(bHasImage ? Texture : nullptr);
		Entry->LastUseSerial = ++FavoriteThumbnailLoader::CacheUseSerial;
	}

	void ResetFavoriteThumbnailCache()
	{
		check(IsInGameThread());
		FavoriteThumbnailLoader::CachedThumbnails.Reset();
	}

	void ShutdownFavoriteThumbnailLoader()
	{
		check(IsInGameThread());
		FavoriteThumbnailLoader::bShuttingDown = true;
		for (const FavoriteThumbnailLoader::FOwnedThumbnailTask& Entry : FavoriteThumbnailLoader::Tasks)
		{
			if (Entry.Request)
			{
				Entry.Request->bCanceled.Store(true);
			}
			if (Entry.Task)
			{
				Entry.Task->EnsureCompletion();
			}
		}
		FavoriteThumbnailLoader::Tasks.Reset();
		FavoriteThumbnailLoader::ExternalCacheIndexes.Reset();
		FavoriteThumbnailLoader::CachedThumbnails.Reset();
	}

	void RestartFavoriteThumbnailLoader()
	{
		check(IsInGameThread());
		FavoriteThumbnailLoader::bShuttingDown = false;
	}
}
