// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HolePunch/UnrealCanvasPunchTmvCache.h"

#include "Editor.h"
#include "Encoder/ITmvMediaEncoderFactory.h"
#include "Encoder/TmvMediaEncoderOptions.h"
#include "FileMediaSource.h"
#include "HAL/FileManager.h"
#include "ITmvMediaModule.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/OutputDeviceNull.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "StructUtils/InstancedStruct.h"
#include "Transcoder/ITmvMediaTranscodeJobManager.h"
#include "Transcoder/ITmvMediaTranscodeJobRunner.h"
#include "Transcoder/TmvMediaTranscodeJob.h"
#include "Transcoder/TmvMediaTranscodeJobBuilder.h"
#include "Transcoder/TmvMediaTranscodeList.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasPunchTmv, Log, All);

namespace UnrealCanvasPunchTmv
{
	/** The APV encoder TmvMedia registers. */
	static const FLazyName EncoderName(TEXT("OpenApv"));
	static const FLazyName MuxerName(TEXT("Tmv"));

	struct FEncoderOverride
	{
		const TCHAR* Name;
		const TCHAR* Value;
	};

	/**
	 * What the transcode asks the APV encoder for on top of its defaults.
	 * Standard quality (constant QP 36) keeps generated video looking like its
	 * source at about a third of the size of Maximum, which fills the band's
	 * bit rate whatever the content. Standard is also the encoder's default, but
	 * naming it pins it and records it in the done marker, so TMVs made before
	 * the encoder had quality levels (an empty marker) are rebuilt.
	 *
	 * Set by property name: an encoder without these settings keeps its defaults.
	 */
	static constexpr FEncoderOverride EncoderOverrides[] =
	{
		{ TEXT("Quality"), TEXT("Standard") },
	};

	struct FEntry
	{
		FUnrealCanvasPunchTmvCache::EState State = FUnrealCanvasPunchTmvCache::EState::None;
		FGuid JobId;
		FString TmvPath;
		/** The overrides the transcode was made with, written to its done marker. */
		FString EncoderSettings;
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

	/** A transcode still running at exit never reaches OnJobFinished, and its
	 *  input source would otherwise be released during static destruction,
	 *  after the UObject system has shut down. The throttle opt-out goes too,
	 *  while GEditor is still up, so the editor never calls into this module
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

	/** The transcode reads its source through a media player that advances with
	 *  the engine tick, so a backgrounded editor idling at a few frames a second
	 *  would crawl through it. Opting out while one runs is what Movie Render
	 *  Queue does for the same reason. */
	static bool IsAnyEncoding()
	{
		for (const TPair<FString, FEntry>& Pair : Entries)
		{
			if (Pair.Value.State == FUnrealCanvasPunchTmvCache::EState::Encoding)
			{
				return true;
			}
		}
		return false;
	}

	static FString CacheDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("UnrealCanvasTmvCache"));
	}

	/**
	 * The cache key: the file's content, not its path. A dropped video plays
	 * from where it was dropped until its import lands, then from the byte-
	 * identical copy in the project's blob store. Keyed by path, a TMV made
	 * during the import would be orphaned the moment the copy took over.
	 *
	 * The size and the first and last megabyte stand in for a full hash, which
	 * on a large clip would cost seconds each time a file opens.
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

	static FString TmvPathFor(const FString& Key)
	{
		return CacheDir() / Key + TEXT(".tmv");
	}

	/** Written after a transcode completes. A .tmv without it may be the
	 *  remains of a run the editor did not live to finish. */
	static FString DoneMarkerFor(const FString& TmvPath)
	{
		return TmvPath + TEXT(".done");
	}

	/** Applies EncoderOverrides to Options. Returns the ones that took, one
	 *  "Name=Value" line each: what a done marker records. */
	static FString ApplyEncoderOverrides(TInstancedStruct<FTmvMediaEncoderOptions>& Options)
	{
		FString Applied;
		const UScriptStruct* Struct = Options.GetScriptStruct();
		uint8* Memory = Options.GetMutableMemory();
		if (!Struct || !Memory)
		{
			return Applied;
		}
		for (const FEncoderOverride& Override : EncoderOverrides)
		{
			const FProperty* Property = Struct->FindPropertyByName(Override.Name);
			if (!Property)
			{
				static bool bReported = false;
				if (!bReported)
				{
					UE_LOGF(LogUnrealCanvasPunchTmv, Log, "the APV encoder has no %ls setting; TMVs use its default", Override.Name);
					bReported = true;
				}
				continue;
			}
			FOutputDeviceNull Quiet;
			if (Property->ImportText_Direct(Override.Value, Property->ContainerPtrToValuePtr<void>(Memory), nullptr, PPF_None, &Quiet))
			{
				Applied += FString::Printf(TEXT("%s=%s\n"), Override.Name, Override.Value);
			}
			else
			{
				UE_LOGF(LogUnrealCanvasPunchTmv, Warning, "the APV encoder refused %ls=%ls; TMVs use its default", Override.Name, Override.Value);
			}
		}
		return Applied;
	}

	/** The overrides a transcode started now would be made with. Unset while
	 *  the encoder is not loaded. */
	static TOptional<FString> CurrentEncoderSettings()
	{
		static TOptional<FString> Settings;
		if (!Settings.IsSet())
		{
			ITmvMediaModule* TmvModule = ITmvMediaModule::Get();
			if (const TSharedPtr<ITmvMediaEncoderFactory, ESPMode::ThreadSafe> Encoder =
				TmvModule ? TmvModule->FindEncoderFactory(EncoderName) : nullptr)
			{
				TInstancedStruct<FTmvMediaEncoderOptions> Options;
				Encoder->GetEncoderOptions(Options);
				Settings = ApplyEncoderOverrides(Options);
			}
		}
		return Settings;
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
				FFileHelper::SaveStringToFile(Entry.EncoderSettings, *DoneMarkerFor(Entry.TmvPath));
				Entry.State = FUnrealCanvasPunchTmvCache::EState::Ready;
				UE_LOGF(LogUnrealCanvasPunchTmv, Log, "tmv ready: %ls", *Entry.TmvPath);
			}
			else
			{
				Entry.State = FUnrealCanvasPunchTmvCache::EState::Failed;
				UE_LOGF(LogUnrealCanvasPunchTmv, Warning, "tmv transcode did not complete (reason %d, error %d): %ls",
					static_cast<int32>(Job->StopReason), Job->bIsError ? 1 : 0, *Entry.TmvPath);
			}
			Entry.InputSource.Reset();
			return;
		}
	}
}

bool FUnrealCanvasPunchTmvCache::IsTmv(const FString& File)
{
	return FPaths::GetExtension(File).Equals(TEXT("tmv"), ESearchCase::IgnoreCase);
}

FString FUnrealCanvasPunchTmvCache::FindReady(const FString& Source)
{
	using namespace UnrealCanvasPunchTmv;

	const FString Key = KeyFor(Source);
	if (Key.IsEmpty())
	{
		return FString();
	}

	if (const FEntry* Entry = Entries.Find(Key))
	{
		return Entry->State == EState::Ready ? Entry->TmvPath : FString();
	}

	// Finished in an earlier session.
	const FString TmvPath = TmvPathFor(Key);
	FString MadeWith;
	if (FFileHelper::LoadFileToString(MadeWith, *DoneMarkerFor(TmvPath)) && IFileManager::Get().FileSize(*TmvPath) > 0)
	{
		// Made with other encoder settings (an empty marker is the encoder's
		// defaults): not ready, so the next request rebuilds it in place.
		if (const TOptional<FString> Current = CurrentEncoderSettings(); Current.IsSet() && MadeWith != *Current)
		{
			UE_LOGF(LogUnrealCanvasPunchTmv, Log, "tmv made with other encoder settings, rebuilt on next request: %ls", *TmvPath);
			return FString();
		}
		FEntry& Entry = Entries.Add(Key);
		Entry.State = EState::Ready;
		Entry.TmvPath = TmvPath;
		return TmvPath;
	}
	return FString();
}

void FUnrealCanvasPunchTmvCache::Request(const FString& Source, FName SourcePlayer, bool bRetryFailed)
{
	using namespace UnrealCanvasPunchTmv;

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
	Entry.TmvPath = TmvPathFor(Key);
	Entry.State = EState::Failed;
	// The encode writes over TmvPath. A marker left from an earlier run next to
	// that growing file would let a crash mid-encode pass the partial file off
	// as finished to the next session's FindReady.
	IFileManager::Get().Delete(*DoneMarkerFor(Entry.TmvPath), /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);

	ITmvMediaModule* TmvModule = ITmvMediaModule::Get();
	ITmvMediaTranscodeJobRunner* Runner = ITmvMediaTranscodeJobRunner::Get();
	const TSharedPtr<ITmvMediaEncoderFactory, ESPMode::ThreadSafe> Encoder =
		TmvModule ? TmvModule->FindEncoderFactory(EncoderName) : nullptr;
	if (!Runner || !Encoder)
	{
		UE_LOGF(LogUnrealCanvasPunchTmv, Warning, "no tmv transcode: TmvMedia or its APV encoder is not loaded");
		return;
	}

	if (!JobFinishedHandle.IsValid())
	{
		JobFinishedHandle = Runner->GetOnJobFinished().AddStatic(&UnrealCanvasPunchTmv::OnJobFinished);
	}
	if (!bPreExitRegistered)
	{
		FCoreDelegates::OnEnginePreExit.AddStatic(&UnrealCanvasPunchTmv::ReleaseAtExit);
		bPreExitRegistered = true;
	}
	if (!bThrottleOptOutRegistered && GEditor)
	{
		UEditorEngine::FShouldDisableCPUThrottling OptOut =
			UEditorEngine::FShouldDisableCPUThrottling::CreateStatic(&UnrealCanvasPunchTmv::IsAnyEncoding);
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
	Entry.EncoderSettings = ApplyEncoderOverrides(Item.EncoderOptions);

	UTmvMediaTranscodeJob* Job = FTmvMediaTranscodeJobBuilder(Item).Build();
	if (!Job)
	{
		UE_LOGF(LogUnrealCanvasPunchTmv, Warning, "tmv transcode job could not be built for %ls", *Source);
		Entry.InputSource.Reset();
		return;
	}

	Entry.JobId = Job->GetId();
	Entry.State = EState::Encoding;
	UE_LOGF(LogUnrealCanvasPunchTmv, Log, "tmv transcode queued: %ls -> %ls (read with %ls)",
		*Source, *Entry.TmvPath, SourcePlayer.IsNone() ? TEXT("UE's choice") : *SourcePlayer.ToString());

	// May finish synchronously if Start fails, which flips the entry to Failed.
	Runner->EnqueueJob(Job);
}

void FUnrealCanvasPunchTmvCache::Invalidate(const FString& Source)
{
	using namespace UnrealCanvasPunchTmv;

	const FString Key = KeyFor(Source);
	if (Key.IsEmpty())
	{
		return;
	}
	FEntry& Entry = Entries.FindOrAdd(Key);
	if (Entry.State == EState::Encoding)
	{
		// The path is also the running encode's output, which replaces the bad file.
		UE_LOGF(LogUnrealCanvasPunchTmv, Warning, "tmv for %ls would not play; a transcode already running replaces it", *Source);
		return;
	}

	const FString TmvPath = TmvPathFor(Key);
	IFileManager::Get().Delete(*DoneMarkerFor(TmvPath), /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
	IFileManager::Get().Delete(*TmvPath, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
	Entry.State = EState::Failed;
	Entry.TmvPath = TmvPath;
	UE_LOGF(LogUnrealCanvasPunchTmv, Warning, "tmv for %ls would not play; dropped, so Make TMV rebuilds it", *Source);
}

FUnrealCanvasPunchTmvCache::EState FUnrealCanvasPunchTmvCache::GetState(const FString& Source, float* OutProgress)
{
	using namespace UnrealCanvasPunchTmv;

	if (OutProgress)
	{
		*OutProgress = 0.0f;
	}

	// KeyFor stats the file and reuses its key while the size and modification
	// time match, so this stays cheap per tick and never answers for old content.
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
