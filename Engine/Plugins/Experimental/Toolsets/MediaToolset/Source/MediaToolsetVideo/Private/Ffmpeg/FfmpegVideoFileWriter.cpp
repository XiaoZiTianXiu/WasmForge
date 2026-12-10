// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaToolsetVideo/FfmpegVideoBackends.h"

#include "HAL/Platform.h"
#include "HAL/PlatformProperties.h"

#if PLATFORM_DESKTOP

#include "Ffmpeg/FfmpegProcess.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "HAL/UnrealMemory.h"
#include "Logging/LogMacros.h"
#include "Math/UnrealMathUtility.h"
#include "MediaToolsetVideoLog.h"
#include "Misc/Paths.h"
#include "Misc/Optional.h"
#include "Misc/ScopeLock.h"
#include "Templates/Function.h"

#include <atomic>

static TAutoConsoleVariable<float> CVarMediaToolsetVideoFfmpegStallTimeoutSeconds(
	TEXT("r.MediaToolsetVideo.FfmpegStallTimeoutSeconds"),
	30.0f,
	TEXT("How long the ffmpeg video writer lets ffmpeg make no progress before stopping it: one write of frame data it does not accept, or a Finalize during which the file stops changing. 0 disables both checks, leaving Finalize bounded only by its 600 second cap."));

static TAutoConsoleVariable<float> CVarMediaToolsetVideoFfmpegMaxGapFillSeconds(
	TEXT("r.MediaToolsetVideo.FfmpegMaxGapFillSeconds"),
	5.0f,
	TEXT("The longest stretch without new frames that the ffmpeg video writer fills by repeating the last frame. A longer gap is shortened to this in the file, and logged, so a long stall does not cost its full length in encoded frames."));

namespace UE::MediaToolsetVideo
{
namespace
{
	/**
	 * For listing encoders and other short queries that should answer at once. The encoder probe runs on the game
	 * thread the first time a recording starts, so this bounds that stall; a healthy ffmpeg answers in a tenth of
	 * a second.
	 */
	constexpr double FfmpegQueryTimeoutSeconds = 10.0;

	/** How long a failing ffmpeg gets to exit, so its stderr can explain the failure. */
	constexpr double FfmpegFailureExitSeconds = 10.0;

	/** The most Finalize waits however steadily the file keeps growing. */
	constexpr double FfmpegFinalizeHardCapSeconds = 600.0;

	/** How often Finalize checks whether ffmpeg has exited and whether the file has grown. */
	constexpr double FfmpegFinalizePollSeconds = 0.1;

	/**
	 * Absorbs the rounding in a timestamp times a rate, so 0.29 seconds at 100 frames per second is tick 29
	 * rather than the 28.999999999999996 the product comes to.
	 */
	constexpr double FfmpegTickTolerance = 1e-6;

	/**
	 * Collapsed gaps reported one by one; later ones go to the log at Log verbosity and into one summary at
	 * Finalize, since a uniformly slow editor can collapse every gap.
	 */
	constexpr int32 FfmpegMaxGapWarnings = 3;

	/** Used when Open is given no nominal rate. Recording passes 0 to mean every presented frame. */
	constexpr double FfmpegDefaultOutputRate = 60.0;

	/** In preference order. libopenh264 is what distributions that leave out GPL code ship. */
	const TCHAR* const FfmpegH264Encoders[] = { TEXT("libx264"), TEXT("libopenh264") };

	/**
	 * Runs `ffmpeg -encoders` and picks the H.264 encoder from it, or says why there is none. Each listing row after
	 * the "------" separator is a capability column followed by the encoder's name.
	 */
	Ffmpeg::FFfmpegProbeCache::FOutcome ProbeFfmpegH264Encoder(const FString& FfmpegPath)
	{
		Ffmpeg::FFfmpegProbeCache::FOutcome Outcome;
		const FString Arguments[] = { TEXT("-hide_banner"), TEXT("-encoders") };
		TArray<uint8> StdOut;
		FString StdErr;
		int32 ReturnCode = 0;
		if (!Ffmpeg::RunProcess(FfmpegPath, Arguments, FfmpegQueryTimeoutSeconds, StdOut, StdErr, ReturnCode, Outcome.Value))
		{
			return Outcome;
		}
		if (ReturnCode != 0)
		{
			Outcome.Value = FString::Printf(TEXT("ffmpeg at %s could not list its encoders (exit code %d): %s"), *FfmpegPath, ReturnCode, *StdErr);
			return Outcome;
		}

		TArray<FString> Lines;
		Ffmpeg::ProcessOutputToString(StdOut).ParseIntoArrayLines(Lines);
		TArray<FString> Offered;
		bool bPastHeader = false;
		for (const FString& Line : Lines)
		{
			if (!bPastHeader)
			{
				bPastHeader = Line.TrimStart().StartsWith(TEXT("------"));
				continue;
			}
			TArray<FString> Columns;
			Line.ParseIntoArrayWS(Columns);
			if (Columns.Num() >= 2)
			{
				Offered.Add(Columns[1]);
			}
		}

		FString Chosen;
		for (const TCHAR* Candidate : FfmpegH264Encoders)
		{
			if (Offered.Contains(Candidate))
			{
				Chosen = Candidate;
				break;
			}
		}

		UE_LOGF(LogMediaToolsetVideo, Verbose, "ffmpeg at %ls encodes H.264 with %ls.", *FfmpegPath, Chosen.IsEmpty() ? TEXT("nothing") : *Chosen);
		if (Chosen.IsEmpty())
		{
			Outcome.Value = FString::Printf(TEXT("ffmpeg at %s has no H.264 encoder; it needs one built with libx264 or libopenh264."), *FfmpegPath);
			return Outcome;
		}
		Outcome.bSucceeded = true;
		Outcome.Value = Chosen;
		return Outcome;
	}

	/**
	 * The H.264 encoder ffmpeg at FfmpegPath offers. Probed once per executable and remembered, failures included,
	 * until the file changes, since IsSupported asks on the game thread at every recording's start.
	 */
	bool FindFfmpegH264Encoder(const FString& FfmpegPath, FString& OutEncoder, FString& OutError)
	{
		static Ffmpeg::FFfmpegProbeCache Cache;
		const FFileStatData Stat = Ffmpeg::FFfmpegProbeCache::StatExecutable(FfmpegPath);
		TOptional<Ffmpeg::FFfmpegProbeCache::FOutcome> Outcome = Cache.Find(FfmpegPath, Stat);
		if (!Outcome)
		{
			Outcome = ProbeFfmpegH264Encoder(FfmpegPath);
			Cache.Add(FfmpegPath, Stat, *Outcome);
		}
		if (!Outcome->bSucceeded)
		{
			OutError = Outcome->Value;
			return false;
		}
		OutEncoder = Outcome->Value;
		return true;
	}

	/** Test overrides; empty fields and negative values mean the real configuration. */
	struct FFfmpegWriterConfig
	{
		FString ExecutablePath;
		FString Encoder;
		TArray<FString> ArgumentsOverride;
		double StallTimeoutSeconds = -1.0;
		double MaxGapFillSeconds = -1.0;
		TFunction<void(void*)> OnChildStdInRead;
		TFunction<void()> OnStdInWrite;
	};
}

/**
 * Encodes by piping raw BGRA frames to an ffmpeg process that writes the MP4.
 *
 * Raw video on a pipe carries no timestamps, so this writer turns the caller's variable-rate frames into a constant
 * output rate itself. Output tick K is at K / Rate seconds. A frame stamped T belongs to tick floor(T * Rate), the
 * last tick at or before T, so it lands in the file less than one tick early and a reader asking for T finds it.
 * The first frame is tick 0, as recordings start at zero. Each frame is held as pending until the next one arrives,
 * then written once for every tick from its own up to the newcomer's, so it stays on screen until it was replaced.
 * A newcomer whose tick is not past the pending frame's is dropped, since that tick is already filled. Finalize
 * writes the last pending frame for one tick.
 *
 * A gap longer than r.MediaToolsetVideo.FfmpegMaxGapFillSeconds is filled only up to that limit. The rest of it is
 * cut from the file, every later frame moves earlier by the amount cut, and the gap is logged and recorded.
 */
class FFfmpegVideoFileWriter final : public IVideoFileWriter
{
public:
	explicit FFfmpegVideoFileWriter(FFfmpegWriterConfig InConfig)
		: Config(MoveTemp(InConfig))
	{
	}

	virtual ~FFfmpegVideoFileWriter() override;

	virtual bool Open(const FString& InFilesystemPath, FIntPoint InDimensions, double InFrameRate, FString& OutError) override;

	virtual FIntPoint GetDimensions() const override
	{
		return Dimensions;
	}

	virtual bool WriteFrame(TConstArrayView<FColor> Pixels, double TimeSeconds, FString& OutError) override;

	virtual bool Finalize(FString& OutError) override;

	virtual void CollectWarnings(TArray<FString>& OutWarnings) override
	{
		OutWarnings.Append(MoveTemp(PendingWarnings));
		PendingWarnings.Reset();
	}

	virtual void RequestAbort() override;

	virtual double GetShortenedSeconds() const override
	{
		return static_cast<double>(CollapsedTicks) / OutputRate;
	}

	const TArray<FFfmpegCollapsedGap>& GetCollapsedGaps() const
	{
		return CollapsedGaps;
	}

	uint32 GetProcessId() const
	{
		return Process ? Process->GetProcessId() : 0;
	}

private:
	/**
	 * Replaces Process under ProcessLock, so RequestAbort never reaches a process being destroyed, and destroys the
	 * old one after releasing it, since that waits for the child to end.
	 */
	void SetProcess(TUniquePtr<Ffmpeg::FFfmpegProcess> NewProcess);

	/** Writes the pending frame Count times. */
	bool WritePending(int64 Count, double TimeSeconds, FString& OutError);

	/** Ends the process and deletes the .partial, keeping OutError as the reason every later call reports. */
	void Abandon(const FString& Error, FString& OutError);

	/** Describes a failed write or exit with whatever ffmpeg said on stderr. */
	FString DescribeProcessFailure(const FString& Context, const FString& PipeError);

	double GetStallTimeoutSeconds() const;

	FFfmpegWriterConfig Config;

	/** Changed only by the owning thread, under ProcessLock; read by it freely and by RequestAbort under the lock. */
	TUniquePtr<Ffmpeg::FFfmpegProcess> Process;
	FCriticalSection ProcessLock;
	std::atomic<bool> bAbortRequested{false};

	FIntPoint Dimensions = FIntPoint::ZeroValue;
	FString FinalPath;
	FString PartialPath;
	double OutputRate = FfmpegDefaultOutputRate;

	TArray<FColor> PendingFrame;
	int64 PendingTick = INDEX_NONE;
	int64 TicksWritten = 0;

	/** Ticks cut from gaps so far, subtracted from every later frame's tick. */
	int64 CollapsedTicks = 0;
	TArray<FFfmpegCollapsedGap> CollapsedGaps;

	/** One per collapsed gap up to FfmpegMaxGapWarnings, then a summary, until CollectWarnings takes them. */
	TArray<FString> PendingWarnings;

	/** Seconds cut from the gaps after the first FfmpegMaxGapWarnings, for Finalize's summary. */
	double UnreportedCutSeconds = 0.0;

	/** Set once a write or Finalize fails, and reported by every call after. */
	FString FailureError;
	bool bFinalized = false;
};

double FFfmpegVideoFileWriter::GetStallTimeoutSeconds() const
{
	return Config.StallTimeoutSeconds >= 0.0 ? Config.StallTimeoutSeconds : CVarMediaToolsetVideoFfmpegStallTimeoutSeconds.GetValueOnAnyThread();
}

FFfmpegVideoFileWriter::~FFfmpegVideoFileWriter()
{
	// Killed first: the process holds the .partial open, and Windows cannot delete an open file.
	SetProcess(nullptr);
	// A failed writer already deleted its .partial, and the path may since be another recording's.
	if (!bFinalized && FailureError.IsEmpty() && !PartialPath.IsEmpty())
	{
		IFileManager::Get().Delete(*PartialPath, false, true, true);
	}
}

void FFfmpegVideoFileWriter::SetProcess(TUniquePtr<Ffmpeg::FFfmpegProcess> NewProcess)
{
	TUniquePtr<Ffmpeg::FFfmpegProcess> OldProcess;
	{
		FScopeLock Lock(&ProcessLock);
		OldProcess = MoveTemp(Process);
		Process = MoveTemp(NewProcess);
	}
}

void FFfmpegVideoFileWriter::RequestAbort()
{
	// Set first: a process published after this check in Open is caught by Open's own read of the flag.
	bAbortRequested = true;
	FScopeLock Lock(&ProcessLock);
	if (Process)
	{
		Process->Abort();
	}
}

bool FFfmpegVideoFileWriter::Open(const FString& InFilesystemPath, FIntPoint InDimensions, double InFrameRate, FString& OutError)
{
	if (Process || !PartialPath.IsEmpty())
	{
		OutError = TEXT("This video writer is already open; construct another writer instead.");
		return false;
	}

	Dimensions = FIntPoint(InDimensions.X & ~1, InDimensions.Y & ~1);
	if (Dimensions.X < 2 || Dimensions.Y < 2)
	{
		OutError = FString::Printf(TEXT("Cannot encode a %dx%d video; both dimensions must be at least 2 after rounding to even."), InDimensions.X, InDimensions.Y);
		return false;
	}

	FString FfmpegPath = Config.ExecutablePath;
	if (FfmpegPath.IsEmpty() && !Ffmpeg::ResolveFfmpegExecutable(FfmpegPath, OutError))
	{
		return false;
	}
	if (!FPaths::FileExists(FfmpegPath))
	{
		OutError = FString::Printf(TEXT("ffmpeg was not found at %s."), *FfmpegPath);
		return false;
	}
	FString Encoder = Config.Encoder;
	if (Encoder.IsEmpty() && !FindFfmpegH264Encoder(FfmpegPath, Encoder, OutError))
	{
		return false;
	}

	// Kept to a thousandth of a frame per second and passed as that fraction, so the ticks WriteFrame counts in
	// are the ticks ffmpeg stamps.
	const int64 RateMilli = FMath::Max<int64>(1, FMath::RoundToInt64((InFrameRate > 0.0 ? InFrameRate : FfmpegDefaultOutputRate) * 1000.0));
	OutputRate = static_cast<double>(RateMilli) / 1000.0;
	const FString RateArgument = RateMilli % 1000 == 0
		? FString::Printf(TEXT("%lld"), RateMilli / 1000)
		: FString::Printf(TEXT("%lld/1000"), RateMilli);

	const FString FullPath = FPaths::ConvertRelativePathToFull(InFilesystemPath);
	// Another recording's, possibly live in another editor instance, which must not be replaced. Checked before
	// PartialPath is set, since this writer deletes PartialPath when it fails.
	if (IFileManager::Get().FileExists(*(FullPath + TEXT(".partial"))))
	{
		OutError = FString::Printf(TEXT("Could not start the video: %s.partial already exists."), *FullPath);
		return false;
	}
	FinalPath = FullPath;
	PartialPath = FinalPath + TEXT(".partial");
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FinalPath), true);

	TArray<FString> Arguments = {
		TEXT("-hide_banner"), TEXT("-nostats"), TEXT("-loglevel"), TEXT("error"), TEXT("-n"),
		TEXT("-f"), TEXT("rawvideo"), TEXT("-pix_fmt"), TEXT("bgra"),
		TEXT("-s"), FString::Printf(TEXT("%dx%d"), Dimensions.X, Dimensions.Y),
		TEXT("-r"), RateArgument,
		TEXT("-i"), TEXT("pipe:0"),
		TEXT("-c:v"), Encoder,
	};
	if (Encoder == TEXT("libx264"))
	{
		Arguments.Append({ TEXT("-preset"), TEXT("veryfast") });
	}
	// The container is named because the .partial extension hides it from ffmpeg's inference.
	Arguments.Append({
		TEXT("-pix_fmt"), TEXT("yuv420p"),
		TEXT("-movflags"), TEXT("+faststart"),
		TEXT("-f"), TEXT("mp4"),
		Ffmpeg::MakeFfmpegFileUrl(PartialPath),
	});

	TUniquePtr<Ffmpeg::FFfmpegProcess> NewProcess = MakeUnique<Ffmpeg::FFfmpegProcess>();
	NewProcess->SetStallTimeout(GetStallTimeoutSeconds());
#if WITH_DEV_AUTOMATION_TESTS
	if (Config.OnChildStdInRead)
	{
		NewProcess->SetChildStdInReadHandlerForTesting(Config.OnChildStdInRead);
	}
#endif
	FString LaunchError;
	if (!NewProcess->Launch(FfmpegPath, Config.ArgumentsOverride.IsEmpty() ? Arguments : Config.ArgumentsOverride, LaunchError))
	{
		NewProcess.Reset();
		IFileManager::Get().Delete(*PartialPath, false, true, true);
		PartialPath.Reset();
		OutError = FString::Printf(TEXT("Could not start a %dx%d H.264 encoder: %s"), Dimensions.X, Dimensions.Y, *LaunchError);
		return false;
	}
	SetProcess(MoveTemp(NewProcess));
	if (bAbortRequested)
	{
		Abandon(TEXT("The video writer was abandoned while it opened."), OutError);
		return false;
	}
	UE_LOGF(LogMediaToolsetVideo, Verbose, "Opened a %dx%d %ls writer at %ls frames per second through %ls.",
		Dimensions.X, Dimensions.Y, *Encoder, *RateArgument, *FfmpegPath);
	return true;
}

bool FFfmpegVideoFileWriter::WriteFrame(TConstArrayView<FColor> Pixels, double TimeSeconds, FString& OutError)
{
	if (!FailureError.IsEmpty())
	{
		OutError = FailureError;
		return false;
	}
	if (!Process || bFinalized)
	{
		OutError = TEXT("The video writer is not open.");
		return false;
	}
	const int64 PixelCount = static_cast<int64>(Dimensions.X) * Dimensions.Y;
	if (Pixels.Num() != PixelCount)
	{
		OutError = FString::Printf(TEXT("A frame of %d pixels does not match the %dx%d video."), Pixels.Num(), Dimensions.X, Dimensions.Y);
		return false;
	}

	if (PendingTick == INDEX_NONE)
	{
		PendingFrame.Reset();
		PendingFrame.Append(Pixels.GetData(), Pixels.Num());
		PendingTick = 0;
		return true;
	}

	int64 Tick = FMath::FloorToInt64(TimeSeconds * OutputRate + FfmpegTickTolerance) - CollapsedTicks;
	if (Tick <= PendingTick)
	{
		return true;
	}
	const double MaxGapFillSeconds = Config.MaxGapFillSeconds >= 0.0 ? Config.MaxGapFillSeconds : CVarMediaToolsetVideoFfmpegMaxGapFillSeconds.GetValueOnAnyThread();
	const int64 MaxGapTicks = FMath::Max<int64>(1, FMath::RoundToInt64(MaxGapFillSeconds * OutputRate));
	if (MaxGapFillSeconds > 0.0 && Tick - PendingTick > MaxGapTicks)
	{
		FFfmpegCollapsedGap& Gap = CollapsedGaps.AddDefaulted_GetRef();
		Gap.MediaTimeSeconds = static_cast<double>(PendingTick) / OutputRate;
		Gap.RealSeconds = static_cast<double>(Tick - PendingTick) / OutputRate;
		const double CutSeconds = static_cast<double>(Tick - PendingTick - MaxGapTicks) / OutputRate;
		if (CollapsedGaps.Num() > FfmpegMaxGapWarnings)
		{
			UnreportedCutSeconds += CutSeconds;
			UE_LOGF(LogMediaToolsetVideo, Log, "No new frame arrived for %.3f seconds after %.3f seconds into %ls; the video holds the last frame for %.3f seconds and continues, so it runs %.3f seconds shorter than the recording from there.",
				Gap.RealSeconds, Gap.MediaTimeSeconds, *FinalPath, static_cast<double>(MaxGapTicks) / OutputRate, CutSeconds);
		}
		else
		{
			UE_LOGF(LogMediaToolsetVideo, Warning, "No new frame arrived for %.3f seconds after %.3f seconds into %ls; the video holds the last frame for %.3f seconds and continues, so it runs %.3f seconds shorter than the recording from there.",
				Gap.RealSeconds, Gap.MediaTimeSeconds, *FinalPath, static_cast<double>(MaxGapTicks) / OutputRate, CutSeconds);
			PendingWarnings.Add(FString::Printf(TEXT("A %.1f s gap with no new frames at %.1f s in the video was shortened to %g s (r.MediaToolsetVideo.FfmpegMaxGapFillSeconds), so everything after it plays %.1f s earlier than it happened."),
				Gap.RealSeconds, Gap.MediaTimeSeconds, static_cast<double>(MaxGapTicks) / OutputRate, CutSeconds));
		}
		CollapsedTicks += Tick - PendingTick - MaxGapTicks;
		Tick = PendingTick + MaxGapTicks;
	}
	if (!WritePending(Tick - PendingTick, TimeSeconds, OutError))
	{
		return false;
	}
	FMemory::Memcpy(PendingFrame.GetData(), Pixels.GetData(), PixelCount * sizeof(FColor));
	PendingTick = Tick;
	return true;
}

bool FFfmpegVideoFileWriter::WritePending(int64 Count, double TimeSeconds, FString& OutError)
{
	const TConstArrayView<uint8> Bytes(reinterpret_cast<const uint8*>(PendingFrame.GetData()), PendingFrame.Num() * sizeof(FColor));
	for (int64 Index = 0; Index < Count; ++Index)
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (Config.OnStdInWrite)
		{
			Config.OnStdInWrite();
		}
#endif
		FString PipeError;
		if (!Process->WriteStdIn(Bytes, PipeError))
		{
			Abandon(DescribeProcessFailure(FString::Printf(TEXT("Could not encode the frame at %.3f seconds"), TimeSeconds), PipeError), OutError);
			return false;
		}
		++TicksWritten;
	}
	return true;
}

FString FFfmpegVideoFileWriter::DescribeProcessFailure(const FString& Context, const FString& PipeError)
{
	int32 ReturnCode = 0;
	const bool bExited = Process->WaitForExit(FfmpegFailureExitSeconds, ReturnCode);
	const FString StdErr = Process->GetStdErrText();
	FString Description = FString::Printf(TEXT("%s of the %dx%d video"), *Context, Dimensions.X, Dimensions.Y);
	if (!PipeError.IsEmpty())
	{
		Description += TEXT(": ") + PipeError;
	}
	if (bExited)
	{
		Description += PipeError.IsEmpty()
			? FString::Printf(TEXT(": ffmpeg exited with code %d"), ReturnCode)
			: FString::Printf(TEXT(" ffmpeg exited with code %d"), ReturnCode);
	}
	Description += StdErr.IsEmpty() ? FString(TEXT(".")) : FString::Printf(TEXT(": %s"), *StdErr);
	return Description;
}

void FFfmpegVideoFileWriter::Abandon(const FString& Error, FString& OutError)
{
	SetProcess(nullptr);
	IFileManager::Get().Delete(*PartialPath, false, true, true);
	FailureError = Error;
	OutError = Error;
}

bool FFfmpegVideoFileWriter::Finalize(FString& OutError)
{
	if (!FailureError.IsEmpty())
	{
		OutError = FailureError;
		return false;
	}
	if (!Process || bFinalized)
	{
		OutError = TEXT("The video writer is not open.");
		return false;
	}
	if (PendingTick == INDEX_NONE)
	{
		Abandon(TEXT("Cannot finish a video that has no frames."), OutError);
		return false;
	}
	if (CollapsedGaps.Num() > FfmpegMaxGapWarnings)
	{
		PendingWarnings.Add(FString::Printf(TEXT("%d more gaps with no new frames were shortened the same way, cutting %.1f s more from the video; frames arriving more than r.MediaToolsetVideo.FfmpegMaxGapFillSeconds apart throughout usually mean the editor was rendering very slowly."),
			CollapsedGaps.Num() - FfmpegMaxGapWarnings, UnreportedCutSeconds));
	}
	if (!WritePending(1, static_cast<double>(PendingTick) / OutputRate, OutError))
	{
		return false;
	}
	PendingFrame.Empty();

	Process->CloseStdIn();
	// Writes block while ffmpeg is busy, so most encoding happened during them. What remains after end of input is
	// the encoder's lookahead and the faststart rewrite, so ffmpeg is given as long as the file keeps changing, up to
	// a hard cap. The rewrite moves the index to the front of the file without making it much bigger, so a write that
	// changes only the modification time counts as progress too.
	const double StallTimeoutSeconds = GetStallTimeoutSeconds();
	const double StartSeconds = FPlatformTime::Seconds();
	double LastProgressSeconds = StartSeconds;
	FFileStatData LastFileStat;
	bool bHasFileStat = false;
	int32 ReturnCode = 0;
	while (!Process->WaitForExit(FfmpegFinalizePollSeconds, ReturnCode))
	{
		if (bAbortRequested)
		{
			Abandon(FString::Printf(TEXT("The %dx%d video was abandoned while ffmpeg was finishing it."), Dimensions.X, Dimensions.Y), OutError);
			return false;
		}
		const double NowSeconds = FPlatformTime::Seconds();
		const FFileStatData FileStat = IFileManager::Get().GetStatData(*PartialPath);
		if (!bHasFileStat || FileStat.FileSize != LastFileStat.FileSize || FileStat.ModificationTime != LastFileStat.ModificationTime)
		{
			LastFileStat = FileStat;
			bHasFileStat = true;
			LastProgressSeconds = NowSeconds;
		}
		if (StallTimeoutSeconds > 0.0 && NowSeconds - LastProgressSeconds > StallTimeoutSeconds)
		{
			Abandon(FString::Printf(TEXT("ffmpeg stopped making progress on the %dx%d video for %.0f seconds while finishing it."), Dimensions.X, Dimensions.Y, StallTimeoutSeconds), OutError);
			return false;
		}
		if (NowSeconds - StartSeconds > FfmpegFinalizeHardCapSeconds)
		{
			Abandon(FString::Printf(TEXT("ffmpeg did not finish the %dx%d video within %.0f seconds."), Dimensions.X, Dimensions.Y, FfmpegFinalizeHardCapSeconds), OutError);
			return false;
		}
	}
	if (ReturnCode != 0)
	{
		Abandon(DescribeProcessFailure(TEXT("Could not finish writing"), FString()), OutError);
		return false;
	}
	SetProcess(nullptr);

	// Never replaced: a file already at FinalPath is another recording's.
	if (IFileManager::Get().FileExists(*FinalPath))
	{
		Abandon(FString::Printf(TEXT("Could not save the finished video: %s already exists."), *FinalPath), OutError);
		return false;
	}
	if (!IFileManager::Get().Move(*FinalPath, *PartialPath, false))
	{
		Abandon(FString::Printf(TEXT("Could not move the finished video to %s."), *FinalPath), OutError);
		return false;
	}
	bFinalized = true;
	return true;
}

bool IsFfmpegWriterAvailable(FString& OutError)
{
	FString FfmpegPath;
	FString Encoder;
	return Ffmpeg::ResolveFfmpegExecutable(FfmpegPath, OutError) && FindFfmpegH264Encoder(FfmpegPath, Encoder, OutError);
}

TUniquePtr<IVideoFileWriter> CreateFfmpegVideoFileWriter()
{
	return MakeUnique<FFfmpegVideoFileWriter>(FFfmpegWriterConfig());
}

TUniquePtr<IVideoFileWriter> CreateFfmpegVideoFileWriterAt(const FString& ExecutablePath)
{
	FFfmpegWriterConfig WriterConfig;
	WriterConfig.ExecutablePath = ExecutablePath;
	return MakeUnique<FFfmpegVideoFileWriter>(MoveTemp(WriterConfig));
}

#if WITH_DEV_AUTOMATION_TESTS
TUniquePtr<IVideoFileWriter> CreateFfmpegVideoFileWriterForTesting(const FFfmpegWriterTestOptions& Options)
{
	FFfmpegWriterConfig WriterConfig;
	WriterConfig.ExecutablePath = Options.ExecutablePath;
	WriterConfig.Encoder = Options.Encoder;
	WriterConfig.ArgumentsOverride = Options.ArgumentsOverride;
	WriterConfig.StallTimeoutSeconds = Options.StallTimeoutSeconds;
	WriterConfig.MaxGapFillSeconds = Options.MaxGapFillSeconds;
	WriterConfig.OnChildStdInRead = Options.OnChildStdInRead;
	WriterConfig.OnStdInWrite = Options.OnStdInWrite;
	return MakeUnique<FFfmpegVideoFileWriter>(MoveTemp(WriterConfig));
}

TArray<FFfmpegCollapsedGap> GetFfmpegWriterCollapsedGapsForTesting(const IVideoFileWriter& Writer)
{
	return static_cast<const FFfmpegVideoFileWriter&>(Writer).GetCollapsedGaps();
}

uint32 GetFfmpegWriterProcessIdForTesting(const IVideoFileWriter& Writer)
{
	return static_cast<const FFfmpegVideoFileWriter&>(Writer).GetProcessId();
}
#endif

} // namespace UE::MediaToolsetVideo

#else // PLATFORM_DESKTOP

namespace UE::MediaToolsetVideo
{
bool IsFfmpegWriterAvailable(FString& OutError)
{
	OutError = FString::Printf(TEXT("The ffmpeg video writer is not supported on %s: it launches ffmpeg as a process."), *FString(FPlatformProperties::IniPlatformName()));
	return false;
}

TUniquePtr<IVideoFileWriter> CreateFfmpegVideoFileWriter()
{
	return nullptr;
}

TUniquePtr<IVideoFileWriter> CreateFfmpegVideoFileWriterAt(const FString&)
{
	return nullptr;
}

#if WITH_DEV_AUTOMATION_TESTS
TUniquePtr<IVideoFileWriter> CreateFfmpegVideoFileWriterForTesting(const FFfmpegWriterTestOptions&)
{
	return nullptr;
}

TArray<FFfmpegCollapsedGap> GetFfmpegWriterCollapsedGapsForTesting(const IVideoFileWriter&)
{
	return {};
}

uint32 GetFfmpegWriterProcessIdForTesting(const IVideoFileWriter&)
{
	return 0;
}
#endif
} // namespace UE::MediaToolsetVideo

#endif // PLATFORM_DESKTOP
