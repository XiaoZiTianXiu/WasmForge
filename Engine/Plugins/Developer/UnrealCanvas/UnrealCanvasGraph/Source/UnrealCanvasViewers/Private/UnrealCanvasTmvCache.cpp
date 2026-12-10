// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasTmvCache.h"

#include "Editor.h"
#include "Encoder/ITmvMediaEncoderFactory.h"
#include "FileMediaSource.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "ITmvMediaModule.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Transcoder/ITmvMediaTranscodeJobManager.h"
#include "Transcoder/ITmvMediaTranscodeJobRunner.h"
#include "Transcoder/TmvMediaTranscodeJob.h"
#include "Transcoder/TmvMediaTranscodeJobBuilder.h"
#include "Transcoder/TmvMediaTranscodeList.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasTmv, Log, All);

namespace UnrealCanvasTmvCache
{
	/** The APV encoder TmvMedia registers. */
	static const FLazyName EncoderName(TEXT("OpenApv"));
	static const FLazyName MuxerName(TEXT("Tmv"));

	struct FEntry
	{
		FUnrealCanvasTmvCache::EState State = FUnrealCanvasTmvCache::EState::None;
		FGuid JobId;
		FString TmvPath;
		/** The path the transcode was asked for, for OnFinished. */
		FString Source;
		/** The job reads its input through this; kept alive until the job ends. */
		TStrongObjectPtr<UFileMediaSource> InputSource;
	};

	/** Keyed by cache key, so two paths to one file share a transcode. */
	static TMap<FString, FEntry> Entries;

	/** Source path -> cache key, so a per-tick state query touches no file.
	 *  Size and mtime say when a path's key has to be worked out again. */
	struct FKnownKey
	{
		int64 Size = -1;
		FDateTime Modified;
		FString Key;
	};
	static TMap<FString, FKnownKey> KeysBySource;

	/** Bytes read from each end of a file for its key. */
	constexpr int64 FingerprintChunk = 1 << 20;

	static FDelegateHandle JobFinishedHandle;
	static bool bThrottleOptOutRegistered = false;
	static FDelegateHandle ThrottleOptOutHandle;
	static bool bPreExitRegistered = false;

	/** A transcode still running at exit never reaches OnJobFinished, and its input source would
	 *  otherwise be released during static destruction, after the UObject system has shut down. The
	 *  throttle opt-out goes too, while GEditor is still up, so the editor never calls into this module
	 *  after it is gone. */
	static void ReleaseAtExit()
	{
		Entries.Reset();
		if (ITmvMediaTranscodeJobRunner* Runner = ITmvMediaTranscodeJobRunner::Get(); Runner && JobFinishedHandle.IsValid())
		{
			Runner->GetOnJobFinished().Remove(JobFinishedHandle);
			JobFinishedHandle.Reset();
		}
		if (GEditor && ThrottleOptOutHandle.IsValid())
		{
			GEditor->ShouldDisableCPUThrottlingDelegates.RemoveAll([](const UEditorEngine::FShouldDisableCPUThrottling& Delegate)
			{
				return Delegate.GetHandle() == ThrottleOptOutHandle;
			});
		}
	}

	/** The transcode reads its source through a media player that advances with the engine tick, so a
	 *  backgrounded editor idling at a few frames a second would crawl through it. Opting out while one
	 *  runs is what Movie Render Queue does for the same reason. */
	static bool IsAnyEncoding()
	{
		for (const TPair<FString, FEntry>& Pair : Entries)
		{
			if (Pair.Value.State == FUnrealCanvasTmvCache::EState::Encoding)
			{
				return true;
			}
		}
		return false;
	}

	/** Not the punch's folder (FUnrealCanvasPunchTmvCache, Saved/UnrealCanvasTmvCache): the two caches name files by
	 *  content, so one clip in both was written by one while the other had it open, and the failed write
	 *  took the other's done marker with it. Shared once the port lands and there is one cache. */
	static FString CacheDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("UnrealCanvasBoardTmvCache"));
	}

	/**
	 * The cache key: the file's content, not its path, so a clip at two paths shares one TMV and a copy
	 * that replaces the original keeps it. The size and the first and last megabyte stand in for a full
	 * hash, which on a large clip would cost seconds each time a file opens.
	 */
	static FString KeyFor(const FString& Source)
	{
		const FFileStatData Stat = IFileManager::Get().GetStatData(*Source);
		if (!Stat.bIsValid || Stat.bIsDirectory)
		{
			return FString();
		}
		if (const FKnownKey* Known = KeysBySource.Find(Source);
			Known && Known->Size == Stat.FileSize && Known->Modified == Stat.ModificationTime)
		{
			return Known->Key;
		}

		const TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Source));
		if (!Reader)
		{
			return FString();
		}

		FMD5 Md5;
		const int64 Size = Reader->TotalSize();
		Md5.Update(reinterpret_cast<const uint8*>(&Size), sizeof(Size));

		TArray<uint8> Buffer;
		const int64 Chunk = FMath::Min(Size, FingerprintChunk);
		Buffer.SetNumUninitialized(Chunk);
		Reader->Serialize(Buffer.GetData(), Chunk);
		Md5.Update(Buffer.GetData(), Chunk);
		if (Size > Chunk)
		{
			Reader->Seek(Size - Chunk);
			Reader->Serialize(Buffer.GetData(), Chunk);
			Md5.Update(Buffer.GetData(), Chunk);
		}
		if (Reader->IsError())
		{
			return FString();
		}

		uint8 Digest[16];
		Md5.Final(Digest);
		const FString Key = BytesToHex(Digest, UE_ARRAY_COUNT(Digest)).ToLower();
		KeysBySource.Add(Source, { Stat.FileSize, Stat.ModificationTime, Key });
		return Key;
	}

	static FString TmvPathForKey(const FString& Key)
	{
		return CacheDir() / Key + TEXT(".tmv");
	}

	/** Written after a transcode completes. A .tmv without it may be the remains of a run the editor did
	 *  not live to finish. */
	static FString DoneMarkerFor(const FString& TmvPath)
	{
		return TmvPath + TEXT(".done");
	}

	static void OnJobFinished(UTmvMediaTranscodeJob* Job)
	{
		if (!Job)
		{
			return;
		}

		for (TPair<FString, FEntry>& Pair : Entries)
		{
			FEntry& Entry = Pair.Value;
			if (Entry.JobId != Job->GetId())
			{
				continue;
			}

			const bool bCompleted = Job->StopReason == ETmvMediaTranscodeJobStopReason::Completed
				&& !Job->bIsError
				&& IFileManager::Get().FileSize(*Entry.TmvPath) > 0;
			if (bCompleted)
			{
				FFileHelper::SaveStringToFile(FString(), *DoneMarkerFor(Entry.TmvPath));
				Entry.State = FUnrealCanvasTmvCache::EState::Ready;
				UE_LOGF(LogUnrealCanvasTmv, Log, "tmv ready: %ls", *Entry.TmvPath);
			}
			else
			{
				Entry.State = FUnrealCanvasTmvCache::EState::Failed;
				UE_LOGF(LogUnrealCanvasTmv, Warning, "tmv transcode did not complete (reason %d, error %d): %ls",
					static_cast<int32>(Job->StopReason), Job->bIsError ? 1 : 0, *Entry.TmvPath);
			}
			Entry.InputSource.Reset();
			FUnrealCanvasTmvCache::OnFinished().Broadcast(Entry.Source, Entry.TmvPath, bCompleted);
			return;
		}
	}
}

FUnrealCanvasTmvCache::FOnFinished& FUnrealCanvasTmvCache::OnFinished()
{
	static FOnFinished Event;
	return Event;
}

bool FUnrealCanvasTmvCache::IsTmv(const FString& File)
{
	return FPaths::GetExtension(File).Equals(TEXT("tmv"), ESearchCase::IgnoreCase);
}

FString FUnrealCanvasTmvCache::TmvPathFor(const FString& Source)
{
	const FString Key = UnrealCanvasTmvCache::KeyFor(Source);
	return Key.IsEmpty() ? FString() : UnrealCanvasTmvCache::TmvPathForKey(Key);
}

FString FUnrealCanvasTmvCache::FindReady(const FString& Source)
{
	using namespace UnrealCanvasTmvCache;

	const FString Key = KeyFor(Source);
	if (Key.IsEmpty())
	{
		return FString();
	}

	if (const FEntry* Entry = Entries.Find(Key))
	{
		return Entry->State == EState::Ready ? Entry->TmvPath : FString();
	}

	// Finished in an earlier session, or by the punch.
	const FString TmvPath = TmvPathForKey(Key);
	if (FPaths::FileExists(DoneMarkerFor(TmvPath)) && IFileManager::Get().FileSize(*TmvPath) > 0)
	{
		FEntry& Entry = Entries.Add(Key);
		Entry.State = EState::Ready;
		Entry.TmvPath = TmvPath;
		Entry.Source = Source;
		return TmvPath;
	}
	return FString();
}

void FUnrealCanvasTmvCache::Request(const FString& Source, FName SourcePlayer, bool bRetryFailed)
{
	using namespace UnrealCanvasTmvCache;

	if (IsTmv(Source) || !FindReady(Source).IsEmpty())
	{
		return;
	}

	const FString Key = KeyFor(Source);
	if (Key.IsEmpty())
	{
		return;
	}
	if (const FEntry* Existing = Entries.Find(Key))
	{
		if (!(bRetryFailed && Existing->State == EState::Failed))
		{
			return;
		}
		Entries.Remove(Key);
	}

	FEntry& Entry = Entries.Add(Key);
	Entry.TmvPath = TmvPathForKey(Key);
	Entry.Source = Source;
	Entry.State = EState::Failed;
	// The encode writes over TmvPath. A marker left from an earlier run next to that growing file would
	// let a crash mid-encode pass the partial file off as finished to the next session's FindReady.
	IFileManager::Get().Delete(*DoneMarkerFor(Entry.TmvPath), /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);

	ITmvMediaModule* TmvModule = ITmvMediaModule::Get();
	ITmvMediaTranscodeJobRunner* Runner = ITmvMediaTranscodeJobRunner::Get();
	const TSharedPtr<ITmvMediaEncoderFactory, ESPMode::ThreadSafe> Encoder =
		TmvModule ? TmvModule->FindEncoderFactory(EncoderName) : nullptr;
	if (!Runner || !Encoder)
	{
		UE_LOGF(LogUnrealCanvasTmv, Warning, "no tmv transcode: TmvMedia or its APV encoder is not loaded");
		OnFinished().Broadcast(Source, Entry.TmvPath, false);
		return;
	}

	if (!JobFinishedHandle.IsValid())
	{
		JobFinishedHandle = Runner->GetOnJobFinished().AddStatic(&UnrealCanvasTmvCache::OnJobFinished);
	}
	if (!bPreExitRegistered)
	{
		FCoreDelegates::OnEnginePreExit.AddStatic(&UnrealCanvasTmvCache::ReleaseAtExit);
		bPreExitRegistered = true;
	}
	if (!bThrottleOptOutRegistered && GEditor)
	{
		UEditorEngine::FShouldDisableCPUThrottling OptOut =
			UEditorEngine::FShouldDisableCPUThrottling::CreateStatic(&UnrealCanvasTmvCache::IsAnyEncoding);
		ThrottleOptOutHandle = OptOut.GetHandle();
		GEditor->ShouldDisableCPUThrottlingDelegates.Add(MoveTemp(OptOut));
		bThrottleOptOutRegistered = true;
	}

	UFileMediaSource* Input = NewObject<UFileMediaSource>(GetTransientPackage(), NAME_None, RF_Transient);
	Input->SetFilePath(Source);
#if WITH_EDITORONLY_DATA
	if (!SourcePlayer.IsNone())
	{
		Input->PlatformPlayerNames.Add(FPlatformProperties::IniPlatformName(), SourcePlayer);
	}
#endif
	Entry.InputSource.Reset(Input);

	FTmvMediaTranscodeListItem Item;
	Item.Id = FGuid::NewGuid();
	Item.Name = FPaths::GetBaseFilename(Source);
	Item.Settings.InputSource = ETmvMediaTranscodeInputSource::MediaSource;
	Item.Settings.InputMediaSource = Input;
	Item.Settings.OutputFormat = ETmvMediaTranscodeOutputFormat::Container;
	Item.Settings.Muxer.Name = MuxerName;
	Item.Settings.OutputPath.Path = CacheDir();
	Item.Settings.OutputBaseName = Key;
	Item.Settings.bUseMediaPlayer = true;
	Encoder->GetEncoderOptions(Item.EncoderOptions);

	UTmvMediaTranscodeJob* Job = FTmvMediaTranscodeJobBuilder(Item).Build();
	if (!Job)
	{
		UE_LOGF(LogUnrealCanvasTmv, Warning, "tmv transcode job could not be built for %ls", *Source);
		Entry.InputSource.Reset();
		OnFinished().Broadcast(Source, Entry.TmvPath, false);
		return;
	}

	Entry.JobId = Job->GetId();
	Entry.State = EState::Encoding;
	UE_LOGF(LogUnrealCanvasTmv, Log, "tmv transcode queued: %ls -> %ls (read with %ls)",
		*Source, *Entry.TmvPath, SourcePlayer.IsNone() ? TEXT("UE's choice") : *SourcePlayer.ToString());

	// May finish synchronously if Start fails, which flips the entry to Failed.
	Runner->EnqueueJob(Job);
}

void FUnrealCanvasTmvCache::Invalidate(const FString& Source)
{
	using namespace UnrealCanvasTmvCache;

	const FString Key = KeyFor(Source);
	if (Key.IsEmpty())
	{
		return;
	}
	FEntry& Entry = Entries.FindOrAdd(Key);
	if (Entry.State == EState::Encoding)
	{
		// The path is also the running encode's output, which replaces the bad file.
		UE_LOGF(LogUnrealCanvasTmv, Warning, "tmv for %ls would not play; a transcode already running replaces it", *Source);
		return;
	}

	const FString TmvPath = TmvPathForKey(Key);
	IFileManager::Get().Delete(*DoneMarkerFor(TmvPath), /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
	IFileManager::Get().Delete(*TmvPath, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
	Entry.State = EState::Failed;
	Entry.TmvPath = TmvPath;
	UE_LOGF(LogUnrealCanvasTmv, Warning, "tmv for %ls would not play; dropped, so asking again rebuilds it", *Source);
}

FUnrealCanvasTmvCache::EState FUnrealCanvasTmvCache::GetState(const FString& Source, float* OutProgress)
{
	using namespace UnrealCanvasTmvCache;

	if (OutProgress)
	{
		*OutProgress = 0.0f;
	}

	// KeyFor stats the file and reuses its key while the size and modification time match, so this stays
	// cheap per tick and never answers for old content.
	const FString Key = KeyFor(Source);
	const FEntry* Entry = Key.IsEmpty() ? nullptr : Entries.Find(Key);
	if (!Entry)
	{
		return EState::None;
	}

	if (Entry->State == EState::Encoding && OutProgress)
	{
		if (const ITmvMediaTranscodeJobManager* Manager = ITmvMediaTranscodeJobManager::Get())
		{
			if (const UTmvMediaTranscodeJob* Job = Manager->GetTranscodeJob(Entry->JobId))
			{
				const FTmvMediaTranscodingJobStats Stats = Job->GetJobStats();
				if (Stats.TotalFramesToProcess > 0)
				{
					*OutProgress = FMath::Clamp(float(Stats.ProcessedFrame) / float(Stats.TotalFramesToProcess), 0.0f, 1.0f);
				}
			}
		}
	}
	return Entry->State;
}

/** UnrealCanvas.Tmv.Make: queue a transcode by hand, as Optimise for Scrubbing does, and say how it ends. */
static FAutoConsoleCommand GUnrealCanvasTmvMake(
	TEXT("UnrealCanvas.Tmv.Make"),
	TEXT("Queue a TMV transcode of a file into Unreal Canvas's TMV cache. Arguments: absolute path, then optionally "
	     "the player that reads it (default ElectraPlayer)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
		{
			UE_LOGF(LogUnrealCanvasTmv, Warning, "usage: UnrealCanvas.Tmv.Make <path> [player]");
			return;
		}
		FUnrealCanvasTmvCache::Request(Args[0], FName(Args.Num() > 1 ? *Args[1] : TEXT("ElectraPlayer")), /*bRetryFailed*/ true);
	}));
