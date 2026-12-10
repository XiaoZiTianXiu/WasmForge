// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Transcoder/TmvMediaFileSequenceFrameProducer.h"

#include "Async/Async.h"
#include "Containers/SortedMap.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformFileManager.h"
#include "IImageWrapperModule.h"
#include "ImageUtils.h"
#include "MediaSource.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Templates/Function.h"
#include "TmvMediaLog.h"
#include "Transcoder/TmvMediaFrameConverter.h"
#include "Transcoder/TmvMediaFrameMips.h"
#include "Transcoder/TmvMediaSourceProbe.h"
#include "Transcoder/TmvMediaTranscodeJob.h"
#include "Transcoder/TmvMediaTranscodeMemoryBudget.h"
#include "Utils/TmvMediaPathUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TmvMediaFileSequenceFrameProducer)

#define LOCTEXT_NAMESPACE "TmvMediaFileSequenceFrameProducer"

static float GTmvTranscodeFileSequenceMemoryBudgetFraction = 0.6f;
static FAutoConsoleVariableRef CVarTmvTranscodeFileSequenceMemoryBudgetFraction(
	TEXT("TmvMedia.Transcode.FileSequence.MemoryBudgetFraction"),
	GTmvTranscodeFileSequenceMemoryBudgetFraction,
	TEXT("Lower this when a file-sequence transcode starves the rest of the machine, or raise it to ")
	TEXT("trade memory headroom for throughput on a machine dedicated to transcoding.\n")
	TEXT("Fraction (0.05..1.0) of currently-available physical memory the in-flight frames may occupy. ")
	TEXT("Default 0.6."),
	ECVF_Default);

static float GTmvTranscodeFileSequenceBytesPerFrameScale = 3.0f;
static FAutoConsoleVariableRef CVarTmvTranscodeFileSequenceBytesPerFrameScale(
	TEXT("TmvMedia.Transcode.FileSequence.BytesPerFrameScale"),
	GTmvTranscodeFileSequenceBytesPerFrameScale,
	TEXT("Change this only when the per-frame estimate is wrong for your content: compare the machine's ")
	TEXT("peak working set against the MB/frame the concurrency log reports. This is a cost model, not ")
	TEXT("a tuning knob - use MemoryBudgetFraction to trade memory for throughput.\n")
	TEXT("Multiplier on the decoded mip-chain size covering the converter's parallel buffer set, the ")
	TEXT("source image still alive during ChangeFormat, and the encoder's output buffer. Default 3.0, ")
	TEXT("measured against peak working set on a 16K sequence."),
	ECVF_Default);

namespace UE::TmvMedia
{
	/**
	 * Caps concurrent frame decoding to what physical memory can hold, from the measured size of a
	 * decoded mip 0. Only ever lowers InRequestedThreads, and returns it unchanged when the size is
	 * not yet known or the clamp is disabled.
	 */
	static int32 ComputeFileSequenceConcurrencyLimit(uint64 InMip0Bytes, bool bInGenerateMips, int32 InRequestedThreads)
	{
		if (!IsMemoryAwareConcurrencyEnabled() || InMip0Bytes == 0)
		{
			return InRequestedThreads;
		}

		// A frame in flight holds more than its mip 0: generated mips add a third, and the scale
		// covers the converter's parallel buffer set, the source image still alive during
		// ChangeFormat, and the encoder's output buffer. This path never stages through the GPU, so
		// only physical memory bounds it.
		const double MipChainFactor = bInGenerateMips ? (4.0 / 3.0) : 1.0;
		const uint64 BytesPerFrame = (uint64)(InMip0Bytes * MipChainFactor
			* (double)FMath::Max(1.0f, GTmvTranscodeFileSequenceBytesPerFrameScale));

		// Host only: this path decodes straight into CPU buffers, so it never charges the GPU-shared pool.
		FFrameMemoryCost Cost;
		Cost.HostBytes = BytesPerFrame;

		const FFrameMemoryBudget Budget = ComputeFrameMemoryBudget(
			Cost, GTmvTranscodeFileSequenceMemoryBudgetFraction);

		return ClampConcurrencyToBudget(Budget, InRequestedThreads, TEXT("FileSequenceFrameProducer"));
	}

	/**
	 * Assuming the filename is something like "filename00000.extension"
	 * We are assuming only one extension, not dot naming.
	 * We will look for a numerical value at the end of the filename and return that.
	 */
	bool GetFrameNumberFromFilename(const FString& InFilename, int32& OutFrameNumber)
	{
		// Exclude the extension in case it has a number in it, that doesn't count.
		FString BaseFilename = FPaths::GetBaseFilename(InFilename);

		bool bFoundNumber = false;

		// Find the first digit starting from the right.
		int32 Index = BaseFilename.Len() - 1;
		for (; Index >= 0; --Index)
		{
			if (FChar::IsDigit(BaseFilename[Index]))
			{
				break;
			}
		}

		// Did we find one?
		if (Index >= 0)
		{
			int32 LastNumberIndex = Index;
			// Find the next non digit...
			for (; Index >= 0; --Index)
			{
				bool bIsDigit = FChar::IsDigit(BaseFilename[Index]);
				if (bIsDigit == false)
				{
					break;
				}
			}

			// Index now points to the next non digit.
			// Extract the number.
			Index++;
			if (Index < BaseFilename.Len())
			{
				bFoundNumber = true;
				FString NumberString = BaseFilename.Mid(Index, LastNumberIndex - Index + 1);
				OutFrameNumber = FCString::Atoi(*NumberString);
			}
		}
		return bFoundNumber;
	}

	/** Returns the names of the files in a folder that match InWildcard and are frames, in name order, without hidden files. */
	static TArray<FString> FindFrameFiles(const FString& InDirectory, const TCHAR* InWildcard, TFunctionRef<bool(const FString&)> InIsFrameFile)
	{
		TArray<FString> FileNames;
		IFileManager::Get().FindFiles(FileNames, *InDirectory, InWildcard);
		FileNames.RemoveAll([&InIsFrameFile](const FString& InFileName)
		{
			return InFileName.StartsWith(TEXT(".")) || !InIsFrameFile(InFileName);
		});
		FileNames.Sort();
		return FileNames;
	}
}

UTmvMediaFileSequenceFrameProducer::UTmvMediaFileSequenceFrameProducer()
{
	bHasAsyncQueue = true;
}

bool UTmvMediaFileSequenceFrameProducer::Start(UTmvMediaTranscodeJob* InParentJob)
{
	Super::Start(InParentJob); // set status to "started".

	// A listener of the stage starting can have stopped the job: nothing is read then.
	if (GetStageStatus() != ETmvMediaTranscodeStageStatus::Started)
	{
		return true;
	}

	// This could be either the first image of the sequence, or a directory.
	// Note: must be resolved on the main thread because Zenloader can't flush async load on async thread.
	InputMediaPath = InParentJob->Settings.GetAbsoluteInputPath();
	bFillGapsInSequence = InParentJob->Settings.GetMediaSourceFillGapsInSequence();

	ImageWrapperModule = &FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");

	// Without an override, the frames are output at the rate a media player plays the input at.
	FrameRate = InParentJob->Settings.GetFrameRateOverride().Get(FFrameRate(0, 0));
	if (!FrameRate.IsValid())
	{
		// A media source is made from a file: for a folder, its first frame file, from which the player plays the folder;
		// for a pattern, which names no file, its first frame.
		FString ProbePath = InputMediaPath;
		FString PatternPrefix;
		FString PatternSuffix;
		if (UE::TmvMedia::PathUtils::SplitFramePattern(FPaths::GetCleanFilename(ProbePath), PatternPrefix, PatternSuffix))
		{
			const FString PatternDir = FPaths::GetPath(ProbePath);
			const TArray<FString> FileNames = UE::TmvMedia::FindFrameFiles(PatternDir, TEXT("*"), [&PatternPrefix, &PatternSuffix](const FString& InFileName)
			{
				return UE::TmvMedia::PathUtils::MatchesFramePattern(InFileName, PatternPrefix, PatternSuffix);
			});
			ProbePath = FileNames.IsEmpty() ? ProbePath : FPaths::Combine(PatternDir, FileNames[0]);
		}
		else if (FPaths::DirectoryExists(ProbePath))
		{
			const TArray<FString> FileNames = UE::TmvMedia::FindFrameFiles(ProbePath, TEXT("*"), &UE::TmvMedia::PathUtils::IsImageSequenceFrameFile);
			ProbePath = FileNames.IsEmpty() ? ProbePath : FPaths::Combine(ProbePath, FileNames[0]);
		}
		UMediaSource* MediaSource = InParentJob->Settings.InputSource == ETmvMediaTranscodeInputSource::File
			? UMediaSource::SpawnMediaSourceForString(ProbePath, this)
			: InParentJob->Settings.InputMediaSource.LoadSynchronous();
		SourceProbe = NewObject<UTmvMediaSourceProbe>(this);
		if (!SourceProbe->Open(MediaSource))
		{
			SourceProbe = nullptr;
		}
	}

	if (!SourceProbe)
	{
		StartReading(InParentJob);
	}
	return true;
}

void UTmvMediaFileSequenceFrameProducer::Tick(UTmvMediaTranscodeJob* InParentJob, const FTmvMediaTranscodeJobTime& InTime)
{
	Super::Tick(InParentJob, InTime);

	if (SourceProbe && SourceProbe->Tick(InTime.DeltaTime))
	{
		FrameRate = SourceProbe->GetFrameRate().Get(FFrameRate(0, 0));
		SourceProbe = nullptr;
		StartReading(InParentJob);
	}

	// Read all the files, or stopped: the reading task has returned.
	if (ReadingTask.IsValid() && ReadingTask.IsReady())
	{
		ReadingTask.Reset();
		SetStageStatus(ETmvMediaTranscodeStageStatus::Stopped, InParentJob);
	}
}

void UTmvMediaFileSequenceFrameProducer::StartReading(UTmvMediaTranscodeJob* InParentJob)
{
	if (!FrameRate.IsValid())
	{
		FrameRate = InParentJob->Settings.FrameRate;
		UE_LOGF(LogTmvMedia, Warning, "FileSequenceFrameProducer: no media player could tell the frame rate of \"%ls\", using the Frame Rate setting (%ls).",
			*InputMediaPath, *FrameRate.ToPrettyText().ToString());
	}

	TWeakObjectPtr<UTmvMediaTranscodeJob> ParentJobWeak = InParentJob;
	TWeakObjectPtr<UTmvMediaFileSequenceFrameProducer> SelfWeak(this);

	// The stage stops on the game thread once this has returned (see Tick and RequestStop): from here, the job could be
	// discarded before the task released it.
	ReadingTask = Async(EAsyncExecution::Thread, [SelfWeak, ParentJobWeak, SequencePath = InputMediaPath]()
	{
		TStrongObjectPtr<UTmvMediaTranscodeJob> ParentJob = ParentJobWeak.Pin();
		TStrongObjectPtr<UTmvMediaFileSequenceFrameProducer> Self = SelfWeak.Pin();
		if (ParentJob && Self)
		{
			Self->ProcessAllImages(ParentJob.Get(), SequencePath);
		}
	});
}

void UTmvMediaFileSequenceFrameProducer::RequestStop(UTmvMediaTranscodeJob* InParentJob)
{
	if (SourceProbe)
	{
		SourceProbe->Close();
		SourceProbe = nullptr;
	}

	if (ReadingTask.IsValid() && !ReadingTask.IsReady())
	{
		// Stopping is not immediate, need to wait for the processing thread to return.
		SetStageStatus(ETmvMediaTranscodeStageStatus::Stopping, InParentJob);
		return;
	}

	ReadingTask.Reset();
	Super::RequestStop(InParentJob);
}

void UTmvMediaFileSequenceFrameProducer::ProcessAllImages(UTmvMediaTranscodeJob* InParentJob, const FString& InSequencePath)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UTmvMediaFileSequenceFrameProducer::ProcessAllImages);

	// This could be either the first image of the sequence, a printf-style pattern (frame_%06d.png), or a directory.
	FString SequencePath = InSequencePath;
	FString FileExtension = TEXT("*");

	// A pattern picks one stream out of a folder that holds several, e.g. a render's passes.
	FString PatternPrefix;
	FString PatternSuffix;
	const bool bIsPattern = UE::TmvMedia::PathUtils::SplitFramePattern(FPaths::GetCleanFilename(SequencePath), PatternPrefix, PatternSuffix);
	if (bIsPattern)
	{
		SequencePath = FPaths::GetPath(SequencePath);
	}
	else if (FPaths::FileExists(SequencePath))
	{
		// If a file with an extension is specified, use it to restrict the file search in the folder.
		FileExtension += FPaths::GetExtension(SequencePath, /*IncludeDot*/ true);
		// Extract the folder path.
		SequencePath = FPaths::GetPath(SequencePath);
	}

	if (!FPaths::DirectoryExists(SequencePath))
	{
		const FText Message = FText::Format(LOCTEXT("DirectoryNotFound", "Directory \"{0}\" does not exist"), FText::FromString(SequencePath));
		UE_LOGF(LogTmvMedia, Error, "FileSequenceFrameProducer: %ls.", *Message.ToString());
		UTmvMediaTranscodeJob::SafeReportError(InParentJob, Message);
		return;
	}

	// Get source files. Only image files are frames (a folder can also hold sidecar files). From a media source, the frames
	// are the files the image media player plays; from a file input, any image file the decoder reads.
	const bool bIsMediaSourceInput = InParentJob->Settings.InputSource == ETmvMediaTranscodeInputSource::MediaSource;
	TArray<FString> FoundFiles = UE::TmvMedia::FindFrameFiles(SequencePath, *FileExtension,
		[this, bIsMediaSourceInput, bIsPattern, &PatternPrefix, &PatternSuffix](const FString& FileName)
	{
		if (bIsPattern && !UE::TmvMedia::PathUtils::MatchesFramePattern(FileName, PatternPrefix, PatternSuffix))
		{
			return false;
		}
		return bIsMediaSourceInput ? UE::TmvMedia::PathUtils::IsImageSequenceFrameFile(FileName)
			: ImageWrapperModule->GetImageFormatFromExtension(*FileName) != EImageFormat::Invalid;
	});

	if (FoundFiles.Num() == 0)
	{
		const FText Message = FText::Format(LOCTEXT("NoFiles", "No image files to import in directory \"{0}\" (Extension: {1})"),
			FText::FromString(SequencePath), FText::FromString(FileExtension));
		UE_LOGF(LogTmvMedia, Error, "FileSequenceFrameProducer: %ls.", *Message.ToString());
		UTmvMediaTranscodeJob::SafeReportError(InParentJob, Message);
		return;
	}

	UE_LOGF(LogTmvMedia, Log, "Found %i image files in %ls to import.", FoundFiles.Num(), *SequencePath);


	// Same frame numbering as the image media player for a folder, so the output plays like the source: the number at
	// the end of the file name; of two files with the same number, only one is used; files without a number follow the
	// numbered ones, in name order. A pattern's frame number is its token, as the name can hold other numbers after it.
	TArray<TPair<int32, FString>> Frames;
	{
		TSortedMap<int32, FString> FilesByFrameNumber;
		TArray<FString> UnnumberedFiles;
		int32 LastFrameNumber = -1;
		for (const FString& FileName : FoundFiles)
		{
			int32 FrameNumber = 0;
			if (bIsPattern)
			{
				FrameNumber = FCString::Atoi(*FileName.Mid(PatternPrefix.Len(), FileName.Len() - PatternPrefix.Len() - PatternSuffix.Len()));
			}
			else if (!UE::TmvMedia::GetFrameNumberFromFilename(FileName, FrameNumber))
			{
				UnnumberedFiles.Add(FileName);
				continue;
			}
			if (const FString* SkippedFileName = FilesByFrameNumber.Find(FrameNumber))
			{
				UE_LOGF(LogTmvMedia, Warning, "FileSequenceFrameProducer: \"%ls\" and \"%ls\" both have frame number %d, \"%ls\" is skipped.",
					**SkippedFileName, *FileName, FrameNumber, **SkippedFileName);
			}
			FilesByFrameNumber.Add(FrameNumber, FileName);
			LastFrameNumber = FMath::Max(LastFrameNumber, FrameNumber);
		}

		Frames.Reserve(FilesByFrameNumber.Num() + UnnumberedFiles.Num());
		for (TPair<int32, FString>& Frame : FilesByFrameNumber)
		{
			Frames.Emplace(Frame.Key, MoveTemp(Frame.Value));
		}
		for (FString& FileName : UnnumberedFiles)
		{
			if (LastFrameNumber == MAX_int32)
			{
				UE_LOGF(LogTmvMedia, Warning, "FileSequenceFrameProducer: no frame number left after %d, \"%ls\" and the files without a number after it are skipped.",
					LastFrameNumber, *FileName);
				break;
			}
			Frames.Emplace(++LastFrameNumber, MoveTemp(FileName));
		}
	}

	// A container holds its frames back to back and ends at the first missing one. For a container, a gap plays as the
	// image media player plays it: filled with the file before it, or closed (Fill Gaps In Sequence off, or a gap larger
	// than the player fills). An unreadable file repeats the previous readable one. The frames are then numbered in order.
	const bool bHoldMissingFrames = InParentJob->Settings.OutputFormat == ETmvMediaTranscodeOutputFormat::Container;
	const IConsoleVariable* MaxFrameSequenceGapVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ImgMedia.MaxFrameSequenceGap"));
	const int32 MaxFrameSequenceGap = MaxFrameSequenceGapVariable ? MaxFrameSequenceGapVariable->GetInt() : 10000;
	TSharedRef<TArray<FString>> FilePaths = MakeShared<TArray<FString>>();
	FilePaths->Reserve(Frames.Num());
	TArray<int32> NumFramesPerFile;
	NumFramesPerFile.Reserve(Frames.Num());
	int64 TotalNum = 0;
	for (int32 FileIndex = 0; FileIndex < Frames.Num(); ++FileIndex)
	{
		FilePaths->Add(FPaths::Combine(SequencePath, Frames[FileIndex].Value));
		int32 NumFrames = 1;
		const int32 SequenceGap = Frames.IsValidIndex(FileIndex + 1) ? Frames[FileIndex + 1].Key - Frames[FileIndex].Key - 1 : 0;
		if (bHoldMissingFrames && bFillGapsInSequence && SequenceGap > 0)
		{
			if (SequenceGap < MaxFrameSequenceGap)
			{
				NumFrames += SequenceGap;
			}
			else
			{
				UE_LOGF(LogTmvMedia, Warning, "FileSequenceFrameProducer: ignoring large frame gap (%d frames) from frame %d to %d, like the image media player (ImgMedia.MaxFrameSequenceGap: %d).",
					SequenceGap, Frames[FileIndex].Key, Frames[FileIndex + 1].Key, MaxFrameSequenceGap);
			}
		}
		NumFramesPerFile.Add(NumFrames);
		TotalNum += NumFrames;
	}
	const int32 FirstFrameIndex = Frames[0].Key;

	// Update the video track info
	if (FrameRate.Numerator > 0 && FrameRate.Denominator > 0)
	{
		FTmvMediaFrameProducerTrackInfo LocalVideoTrackInfo = GetVideoTrackInfo();
		LocalVideoTrackInfo.FrameRate = FrameRate;
		LocalVideoTrackInfo.Duration = FTimespan::FromSeconds(LocalVideoTrackInfo.FrameRate.AsInterval() * static_cast<double>(TotalNum));
		SetVideoTrackInfo(LocalVideoTrackInfo);
	}

	// No more frames in flight than the job has: the encoders share the hardware threads between the frames in flight.
	int32 NumThreads = static_cast<int32>(FMath::Min<int64>(UE::TmvMedia::GetRequestedFramesInFlight(InParentJob->Settings.NumProducerThreads), TotalNum));

	// Loop through all frames.
	NumActiveFrames = 0;
	MeasuredMip0Bytes = 0;
	{
		FScopeLock Lock(&UnreadableFilesLock);
		UnreadableFiles.Reset();
	}
	// With the clamp disabled this starts latched, so the loop fans out immediately as it used to.
	bool bConcurrencyClamped = !UE::TmvMedia::IsMemoryAwareConcurrencyEnabled();
	InParentJob->FramesInFlight = bConcurrencyClamped ? NumThreads : 1;
	int32 FileIndex = 0;
	int32 NumFramesLeftForFile = NumFramesPerFile[0];
	for (int64 FrameIndex = 0; FrameIndex < TotalNum; ++FrameIndex)
	{
		// Wait for threads to finish if we have too many. Poll finely: the memory clamp can settle on
		// one or two frames for high-resolution sequences, and at that width the loop sits at capacity
		// on every iteration, so a coarse sleep would be added to each frame's turnaround.
		while (NumActiveFrames >= NumThreads && !IsCancelled(InParentJob))
		{
			FPlatformProcess::Sleep(0.01f);
		}

		// Do we want to cancel? Checked before each frame is dispatched, so none starts after a cancel.
		if (IsCancelled(InParentJob))
		{
			break;
		}

		UTmvMediaTranscodeJob::SafeUpdateProgress(InParentJob, static_cast<int32>(FMath::Min<int64>(FrameIndex + 1, MAX_int32)),
			static_cast<int32>(FMath::Min<int64>(TotalNum, MAX_int32)));

		++NumActiveFrames;

		if (NumFramesLeftForFile == 0)
		{
			++FileIndex;
			NumFramesLeftForFile = NumFramesPerFile[FileIndex];
		}
		--NumFramesLeftForFile;
		// No larger than the last file's frame number: closed gaps only make the count smaller.
		const int32 FrameNumber = bHoldMissingFrames ? static_cast<int32>(FirstFrameIndex + FrameIndex) : Frames[FileIndex].Key;

#if WITH_EDITOR
		EAsyncExecution ExecutionTarget = EAsyncExecution::LargeThreadPool;
#else
		EAsyncExecution ExecutionTarget = EAsyncExecution::ThreadPool;
#endif

		TWeakObjectPtr<UTmvMediaTranscodeJob> ParentJobWeak = InParentJob;
		TWeakObjectPtr<UTmvMediaFileSequenceFrameProducer> SelfWeak(this);

		Async(ExecutionTarget, [SelfWeak, FilePaths, FileIndex, FrameNumber, ParentJobWeak, FirstFrameIndex, bHoldMissingFrames]() mutable
		{
			if (TStrongObjectPtr<UTmvMediaFileSequenceFrameProducer> Self = SelfWeak.Pin())
			{
				if (TStrongObjectPtr<UTmvMediaTranscodeJob> ParentJob = ParentJobWeak.Pin())
				{
					Self->ProcessFrame(ParentJob.Get(), *FilePaths, FileIndex, FrameNumber, FirstFrameIndex, bHoldMissingFrames);
				}
				--Self->NumActiveFrames;
			}
		});

		if (!bConcurrencyClamped)
		{
			// Let the first frame decode on its own before fanning out: the source resolution is only
			// known once an image has been decoded. Waiting on the measurement rather than on the 
			// frame releases the fan-out as soon as the size is known, without also serializing
			// that frame's mip generation, conversion and encode.
			while (MeasuredMip0Bytes.load(std::memory_order_relaxed) == 0
				&& NumActiveFrames > 0
				&& !IsCancelled(InParentJob))
			{
				FPlatformProcess::Sleep(0.01f);
			}

			// Retry on the next frame if this one failed to decode, rather than leaving the budget
			// unset for the rest of the job.
			const uint64 MeasuredBytes = MeasuredMip0Bytes.load(std::memory_order_relaxed);
			if (MeasuredBytes > 0)
			{
				NumThreads = UE::TmvMedia::ComputeFileSequenceConcurrencyLimit(
					MeasuredBytes, InParentJob->Settings.bEnableMipMapping, NumThreads);
				InParentJob->FramesInFlight = NumThreads;
				bConcurrencyClamped = true;
			}
		}
	}

	// Wait for all our tasks to finish.
	while (NumActiveFrames > 0) // todo: add timeout? (there isn't one in ProcessExr either)
	{
		FPlatformProcess::Sleep(0.2f);
	}

	// A frame that cannot be read does not stop the job: it is missing from the output (or held, for a container), and one
	// warning lists them.
	FScopeLock Lock(&UnreadableFilesLock);
	if (!UnreadableFiles.IsEmpty())
	{
		TArray<FString> SortedUnreadableFiles = UnreadableFiles.Array();
		SortedUnreadableFiles.Sort();
		constexpr int32 MaxListedFiles = 10;
		const FString ListedFiles = FString::Join(TArrayView<const FString>(SortedUnreadableFiles).Left(MaxListedFiles), TEXT(", "));
		UE_LOGF(LogTmvMedia, Warning, "FileSequenceFrameProducer: %d of %d files could not be read (corrupted or unsupported files), their frames %ls: %ls%ls",
			UnreadableFiles.Num(), Frames.Num(), bHoldMissingFrames ? TEXT("repeat the previous readable frame") : TEXT("are missing from the output"),
			*ListedFiles, UnreadableFiles.Num() > MaxListedFiles ? TEXT(", ...") : TEXT(""));
	}
}

void UTmvMediaFileSequenceFrameProducer::ProcessFrame(UTmvMediaTranscodeJob* InParentJob, const TArray<FString>& InFilePaths, int32 InFileIndex,
	int32 InFrameNumber, int32 InFirstFrameIndex, bool bInHoldMissingFrames)
{
	// Returns true if the file was read; a file that cannot be read is recorded and not tried again.
	auto TryFile = [this, InParentJob, &InFilePaths, InFrameNumber, InFirstFrameIndex](int32 InCandidateIndex)
	{
		const FString& FilePath = InFilePaths[InCandidateIndex];
		{
			FScopeLock Lock(&UnreadableFilesLock);
			if (UnreadableFiles.Contains(FilePath))
			{
				return false;
			}
		}
		if (ProcessImage(InParentJob, FilePath, InFrameNumber, InFirstFrameIndex))
		{
			return true;
		}
		FScopeLock Lock(&UnreadableFilesLock);
		UnreadableFiles.Add(FilePath);
		return false;
	};

	if (TryFile(InFileIndex) || !bInHoldMissingFrames)
	{
		return;
	}

	// The previous readable file, else the next one (when the first files cannot be read).
	for (int32 CandidateIndex = InFileIndex - 1; CandidateIndex >= 0 && !IsCancelled(InParentJob); --CandidateIndex)
	{
		if (TryFile(CandidateIndex))
		{
			return;
		}
	}
	for (int32 CandidateIndex = InFileIndex + 1; CandidateIndex < InFilePaths.Num() && !IsCancelled(InParentJob); ++CandidateIndex)
	{
		if (TryFile(CandidateIndex))
		{
			return;
		}
	}
}

bool UTmvMediaFileSequenceFrameProducer::IsCancelled(const UTmvMediaTranscodeJob* InParentJob) const
{
	return !IsValid(InParentJob) || !InParentJob->IsRunning() || GetStageStatus() != ETmvMediaTranscodeStageStatus::Started;
}

bool UTmvMediaFileSequenceFrameProducer::ProcessImage(UTmvMediaTranscodeJob* InParentJob, const FString& InImagePath, int32 InFrameNumber, int32 InFirstFrameIndex)
{
	TSharedPtr<FImage> Image = MakeShared<FImage>();

	// Load image into buffer.
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UTmvMediaFileSequenceFrameProducer::ProcessImageCustom:LoadImage);
		if (!FImageUtils::LoadImage(*InImagePath, *Image))
		{
			UE_LOGF(LogTmvMedia, Error, "Failed to load %ls", *InImagePath);
			return false;
		}
	}

	// Convert to linear float16 if not already.
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UTmvMediaFileSequenceFrameProducer::ProcessImageCustom:ChangeFormat);
		Image->ChangeFormat(ERawImageFormat::RGBA16F, EGammaSpace::Linear);
	}

	// Record the decoded size once, so ProcessAllImages can size the concurrency budget. Stored after
	// the format change because that is the representation carried through the rest of the pipeline.
	if (MeasuredMip0Bytes.load(std::memory_order_relaxed) == 0)
	{
		MeasuredMip0Bytes.store((uint64)Image->GetImageSizeBytes(), std::memory_order_relaxed);
	}

	// Push to next stage
	if (UTmvMediaFrameConverter* FrameConverter = InParentJob->GetStage<UTmvMediaFrameConverter>())
	{
		TUniquePtr<FTmvMediaFrameMips> FrameMips = MakeUnique<FTmvMediaFrameMips>();
		FrameMips->TimeInfo.FrameIndex = InFrameNumber;
		FrameMips->TimeInfo.FrameIndexNoOffset = FrameMips->TimeInfo.FrameIndex - InFirstFrameIndex;
		FrameMips->TimeInfo.FrameDuration = FTimespan::FromSeconds(FrameRate.AsInterval());
		FrameMips->TimeInfo.FrameRate = FrameRate;
		FrameMips->TimeInfo.FrameTime = FrameMips->TimeInfo.FrameDuration * FrameMips->TimeInfo.FrameIndex;
		FrameMips->SourceInfo.Filename = InImagePath;
		FrameMips->Init(Image, InParentJob->Settings.bEnableMipMapping);
		FrameConverter->ReceiveMips(InParentJob, MoveTemp(FrameMips));
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
