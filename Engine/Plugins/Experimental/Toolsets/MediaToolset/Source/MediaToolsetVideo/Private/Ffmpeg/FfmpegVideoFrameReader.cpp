// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaToolsetVideo/FfmpegVideoBackends.h"

#include "HAL/Platform.h"
#include "HAL/PlatformProperties.h"

#if PLATFORM_DESKTOP

#include "Algo/BinarySearch.h"
#include "Algo/Sort.h"
#include "Algo/Unique.h"
#include "Containers/Map.h"
#include "Ffmpeg/FfmpegProcess.h"
#include "ImageCore.h"
#include "Logging/LogMacros.h"
#include "Math/UnrealMathUtility.h"
#include "MediaToolsetVideoLog.h"
#include "Misc/CString.h"
#include "Misc/Paths.h"

namespace UE::MediaToolsetVideo
{
namespace
{
	/** Listing packet times demuxes the whole file, without decoding it, so this scales with file size. */
	constexpr double FfprobeTimeoutSeconds = 120.0;

	/** A seek decodes from the previous keyframe, which in a long-GOP file can be thousands of frames. */
	constexpr double FfmpegDecodeTimeoutSeconds = 120.0;

	/** How long a decode that has delivered its frame gets to exit on its own before it is killed. */
	constexpr double FfmpegDecodeExitSeconds = 5.0;

	/**
	 * How far below a frame's time a decode seeks. Input-side -ss returns the first frame at or after the seek
	 * point, and the times ffprobe prints are rounded to microseconds, so seeking to a printed time exactly could
	 * land on the next frame when the rounding went up. Capped at half the gap to the previous frame, so the
	 * previous frame can never qualify instead.
	 */
	constexpr double FfmpegSeekMarginSeconds = 0.0005;

	/** Slack for comparing a requested time against ffprobe's microsecond-rounded frame times. */
	constexpr double FfprobeTimeTolerance = 0.5e-6;

	/** Matches the names the Media Foundation reader gives the same codecs, so callers see one vocabulary. */
	FString DescribeFfmpegCodec(const FString& CodecName)
	{
		if (CodecName == TEXT("h264"))
		{
			return TEXT("H.264");
		}
		if (CodecName == TEXT("hevc"))
		{
			return TEXT("H.265");
		}
		if (CodecName == TEXT("mpeg2video"))
		{
			return TEXT("MPEG-2");
		}
		if (CodecName == TEXT("mpeg4"))
		{
			return TEXT("MPEG-4 Visual");
		}
		if (CodecName == TEXT("mjpeg"))
		{
			return TEXT("Motion JPEG");
		}
		if (CodecName == TEXT("wmv1") || CodecName == TEXT("wmv2") || CodecName == TEXT("wmv3"))
		{
			return TEXT("Windows Media Video");
		}
		return CodecName;
	}

	/** A number from ffprobe output, or 0 for the "N/A" it prints when a value is unknown. */
	double ParseFfprobeNumber(const FString* Value)
	{
		if (!Value || Value->IsEmpty() || (!FChar::IsDigit((*Value)[0]) && (*Value)[0] != TEXT('-') && (*Value)[0] != TEXT('.')))
		{
			return 0.0;
		}
		return FCString::Atod(**Value);
	}

	/** A rate such as "30000/1001", or 0 for the "0/0" ffprobe prints when it has none. */
	double ParseFfprobeRate(const FString* Value)
	{
		FString Numerator;
		FString Denominator;
		if (!Value || !Value->Split(TEXT("/"), &Numerator, &Denominator))
		{
			return ParseFfprobeNumber(Value);
		}
		const double DenominatorValue = ParseFfprobeNumber(&Denominator);
		return DenominatorValue > 0.0 ? ParseFfprobeNumber(&Numerator) / DenominatorValue : 0.0;
	}

	/** The "flat" output of ffprobe: streams.stream.<index>.<key>=<value> and format.<key>=<value> lines. */
	struct FFfprobeFlatOutput
	{
		TMap<int32, TMap<FString, FString>> Streams;
		TMap<FString, FString> Format;
	};

	FFfprobeFlatOutput ParseFfprobeFlatOutput(const FString& Text)
	{
		FFfprobeFlatOutput Output;
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines);
		for (const FString& Line : Lines)
		{
			FString Key;
			FString Value;
			if (!Line.Split(TEXT("="), &Key, &Value))
			{
				continue;
			}
			Value = Value.TrimStartAndEnd().TrimQuotes();

			static const FString StreamPrefix = TEXT("streams.stream.");
			static const FString FormatPrefix = TEXT("format.");
			if (Key.StartsWith(StreamPrefix))
			{
				FString IndexText;
				FString Field;
				if (Key.Mid(StreamPrefix.Len()).Split(TEXT("."), &IndexText, &Field) && !IndexText.IsEmpty() && IndexText.IsNumeric())
				{
					Output.Streams.FindOrAdd(FCString::Atoi(*IndexText)).Add(Field, Value);
				}
			}
			else if (Key.StartsWith(FormatPrefix))
			{
				Output.Format.Add(Key.Mid(FormatPrefix.Len()), Value);
			}
		}
		return Output;
	}
}

/**
 * Decodes by launching ffmpeg once per requested frame, after ffprobe has listed every frame's time at Open.
 *
 * The frame table is what makes this reader honour "the frame whose interval covers the request": the answer is
 * the largest listed time at or before the request, chosen here rather than left to how ffmpeg rounds a seek.
 * ffmpeg applies the MP4 edit list itself, so unlike the Media Foundation reader no presentation offset is added.
 */
class FFfmpegVideoFrameReader final : public IVideoFrameReader
{
public:
	explicit FFfmpegVideoFrameReader(TFunction<void(uint32)> InOnProcessLaunched)
		: OnProcessLaunched(MoveTemp(InOnProcessLaunched))
	{
	}

	virtual bool Open(const FString& FilesystemPath, FString& OutError) override;

	virtual const FVideoFileInfo& GetInfo() const override
	{
		return Info;
	}

	virtual bool ReadFrameAt(double InTimeSeconds, FImage& OutImage,
		double& OutActualTimeSeconds, TFunctionRef<bool()> ShouldAbort, FString& OutError) override;

private:
	bool ReadFrameTimes(const FString& FfprobePath, FString& OutError);

	FVideoFileInfo Info;
	FString FileUrl;
	FString FfmpegPath;

	/** Every video frame's presentation time, ascending and distinct. */
	TArray<double> FrameTimes;

	/** The container's start time, which ffmpeg's -ss counts from. */
	double StartTimeSeconds = 0.0;

	TFunction<void(uint32)> OnProcessLaunched;
	bool bOpen = false;
};

bool FFfmpegVideoFrameReader::Open(const FString& FilesystemPath, FString& OutError)
{
	if (bOpen)
	{
		OutError = TEXT("This video reader is already open; construct another reader instead.");
		return false;
	}

	FString FfprobePath;
	if (!Ffmpeg::ResolveFfmpegExecutable(FfmpegPath, OutError) || !Ffmpeg::ResolveFfprobeExecutable(FfprobePath, OutError))
	{
		return false;
	}

	const FString FullPath = FPaths::ConvertRelativePathToFull(FilesystemPath);
	if (!FPaths::FileExists(FullPath))
	{
		OutError = FString::Printf(TEXT("Could not open the video file: %s does not exist."), *FullPath);
		return false;
	}
	FileUrl = Ffmpeg::MakeFfmpegFileUrl(FullPath);

	const FString Arguments[] = {
		TEXT("-v"), TEXT("error"),
		TEXT("-show_entries"), TEXT("stream=index,codec_type,codec_name,width,height,avg_frame_rate,r_frame_rate,duration:format=duration,start_time"),
		TEXT("-of"), TEXT("flat"),
		FileUrl,
	};
	TArray<uint8> StdOut;
	FString StdErr;
	int32 ReturnCode = 0;
	if (!Ffmpeg::RunProcess(FfprobePath, Arguments, FfprobeTimeoutSeconds, StdOut, StdErr, ReturnCode, OutError))
	{
		return false;
	}
	if (ReturnCode != 0)
	{
		OutError = FString::Printf(TEXT("Not a media file ffprobe can read (exit code %d): %s"), ReturnCode, *StdErr);
		return false;
	}

	const FFfprobeFlatOutput Probe = ParseFfprobeFlatOutput(Ffmpeg::ProcessOutputToString(StdOut));
	const TMap<FString, FString>* VideoStream = nullptr;
	int32 VideoStreamIndex = MAX_int32;
	for (const TPair<int32, TMap<FString, FString>>& Stream : Probe.Streams)
	{
		const FString* CodecType = Stream.Value.Find(TEXT("codec_type"));
		if (!CodecType)
		{
			continue;
		}
		if (*CodecType == TEXT("audio"))
		{
			Info.bHasAudio = true;
		}
		else if (*CodecType == TEXT("video") && Stream.Key < VideoStreamIndex)
		{
			VideoStream = &Stream.Value;
			VideoStreamIndex = Stream.Key;
		}
	}
	if (!VideoStream)
	{
		OutError = TEXT("The file has no video stream.");
		return false;
	}

	// Display dimensions: ffprobe's width and height exclude the coded padding below a non-multiple-of-16 size.
	Info.Dimensions = FIntPoint(
		static_cast<int32>(ParseFfprobeNumber(VideoStream->Find(TEXT("width")))),
		static_cast<int32>(ParseFfprobeNumber(VideoStream->Find(TEXT("height")))));
	if (Info.Dimensions.X <= 0 || Info.Dimensions.Y <= 0)
	{
		OutError = TEXT("The video stream does not declare its dimensions.");
		return false;
	}

	Info.VideoCodec = DescribeFfmpegCodec(VideoStream->FindRef(TEXT("codec_name")));
	Info.FrameRate = ParseFfprobeRate(VideoStream->Find(TEXT("avg_frame_rate")));
	if (Info.FrameRate <= 0.0)
	{
		Info.FrameRate = ParseFfprobeRate(VideoStream->Find(TEXT("r_frame_rate")));
	}
	Info.DurationSeconds = ParseFfprobeNumber(Probe.Format.Find(TEXT("duration")));
	if (Info.DurationSeconds <= 0.0)
	{
		Info.DurationSeconds = ParseFfprobeNumber(VideoStream->Find(TEXT("duration")));
	}
	StartTimeSeconds = ParseFfprobeNumber(Probe.Format.Find(TEXT("start_time")));

	if (!ReadFrameTimes(FfprobePath, OutError))
	{
		return false;
	}

	// The same derivation as the Media Foundation reader, so both report the same count for one file.
	Info.FrameCount = Info.FrameRate > 0.0 && Info.DurationSeconds > 0.0
		? FMath::RoundToInt64(Info.DurationSeconds * Info.FrameRate)
		: FrameTimes.Num();

	UE_LOGF(LogMediaToolsetVideo, Verbose, "Decoding %ls (%ls, %dx%d, %d frames between %.6f and %.6f seconds) through %ls.",
		*FullPath, *Info.VideoCodec, Info.Dimensions.X, Info.Dimensions.Y, FrameTimes.Num(), FrameTimes[0], FrameTimes.Last(), *FfmpegPath);
	bOpen = true;
	return true;
}

bool FFfmpegVideoFrameReader::ReadFrameTimes(const FString& FfprobePath, FString& OutError)
{
	// ffprobe demuxes every packet of the stream for this but decodes none of them.
	const FString Arguments[] = {
		TEXT("-v"), TEXT("error"),
		TEXT("-select_streams"), TEXT("v:0"),
		TEXT("-show_entries"), TEXT("packet=pts_time"),
		TEXT("-of"), TEXT("csv=p=0"),
		FileUrl,
	};
	TArray<uint8> StdOut;
	FString StdErr;
	int32 ReturnCode = 0;
	if (!Ffmpeg::RunProcess(FfprobePath, Arguments, FfprobeTimeoutSeconds, StdOut, StdErr, ReturnCode, OutError))
	{
		return false;
	}
	if (ReturnCode != 0)
	{
		OutError = FString::Printf(TEXT("ffprobe could not list the video frames (exit code %d): %s"), ReturnCode, *StdErr);
		return false;
	}

	TArray<FString> Lines;
	Ffmpeg::ProcessOutputToString(StdOut).ParseIntoArrayLines(Lines);
	FrameTimes.Reset(Lines.Num());
	for (const FString& Line : Lines)
	{
		FString Field = Line;
		int32 CommaIndex = INDEX_NONE;
		if (Field.FindChar(TEXT(','), CommaIndex))
		{
			Field.LeftInline(CommaIndex);
		}
		Field.TrimStartAndEndInline();
		if (!Field.IsEmpty() && (FChar::IsDigit(Field[0]) || Field[0] == TEXT('-')))
		{
			// pts_time counts from the container's start_time, and callers count from the start of playback.
			FrameTimes.Add(FCString::Atod(*Field) - StartTimeSeconds);
		}
	}

	// Packets are listed in decode order, which B-frames take out of presentation order.
	Algo::Sort(FrameTimes);
	FrameTimes.SetNum(Algo::Unique(FrameTimes, [](double A, double B) { return FMath::Abs(A - B) <= FfprobeTimeTolerance; }));
	if (FrameTimes.IsEmpty())
	{
		OutError = TEXT("The video stream has no frames with presentation times.");
		return false;
	}
	return true;
}

bool FFfmpegVideoFrameReader::ReadFrameAt(double InTimeSeconds, FImage& OutImage,
	double& OutActualTimeSeconds, TFunctionRef<bool()> ShouldAbort, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("No video file is open.");
		return false;
	}

	double RequestedSeconds = FMath::Max(0.0, InTimeSeconds);
	if (Info.DurationSeconds > 0.0)
	{
		RequestedSeconds = FMath::Min(RequestedSeconds, Info.DurationSeconds);
	}
	else
	{
		const double LastFrameEnd = FrameTimes.Last() + (Info.FrameRate > 0.0 ? 1.0 / Info.FrameRate : 0.0);
		if (RequestedSeconds > LastFrameEnd)
		{
			OutError = FString::Printf(TEXT("Cannot read %.3f seconds: it is past the last frame, and the file declares no duration to clamp to."), RequestedSeconds);
			return false;
		}
	}

	// A request before the first frame gets the first frame, reported at its own later time.
	const int32 FrameIndex = FMath::Max(0, Algo::UpperBound(FrameTimes, RequestedSeconds + FfprobeTimeTolerance) - 1);
	const double FrameTime = FrameTimes[FrameIndex];
	const double Margin = FrameIndex > 0
		? FMath::Min(FfmpegSeekMarginSeconds, 0.5 * (FrameTime - FrameTimes[FrameIndex - 1]))
		: FfmpegSeekMarginSeconds;
	// ffmpeg's input -ss counts from the start of playback too.
	const double SeekSeconds = FMath::Max(0.0, FrameTime - Margin);

	if (ShouldAbort())
	{
		OutError = TEXT("Video decoding was stopped before reaching the requested time.");
		return false;
	}

	// -noautorotate keeps the output at the stream's stored dimensions, which are the ones Info reports.
	const FString Arguments[] = {
		TEXT("-nostdin"), TEXT("-hide_banner"), TEXT("-v"), TEXT("error"),
		TEXT("-ss"), FString::Printf(TEXT("%.6f"), SeekSeconds),
		TEXT("-noautorotate"),
		TEXT("-i"), FileUrl,
		TEXT("-map"), TEXT("0:v:0"),
		TEXT("-frames:v"), TEXT("1"),
		TEXT("-an"), TEXT("-sn"), TEXT("-dn"),
		TEXT("-f"), TEXT("rawvideo"), TEXT("-pix_fmt"), TEXT("bgra"),
		TEXT("pipe:1"),
	};
	Ffmpeg::FFfmpegProcess Process;
	if (!Process.Launch(FfmpegPath, Arguments, OutError))
	{
		return false;
	}
	if (OnProcessLaunched)
	{
		OnProcessLaunched(Process.GetProcessId());
	}
	Process.CloseStdIn();

	FImage Frame(Info.Dimensions.X, Info.Dimensions.Y, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	bool bAborted = false;
	FString ReadError;
	if (!Process.ReadStdOut(Frame.RawData, FfmpegDecodeTimeoutSeconds, ShouldAbort, bAborted, ReadError))
	{
		if (bAborted)
		{
			OutError = TEXT("Video decoding was stopped before reaching the requested time.");
			return false;
		}
		const FString StdErr = Process.GetStdErrText();
		OutError = FString::Printf(TEXT("Could not decode a frame at %.3f seconds: %s%s%s"),
			RequestedSeconds, *ReadError, StdErr.IsEmpty() ? TEXT("") : TEXT(" "), *StdErr);
		return false;
	}

	int32 ReturnCode = 0;
	if (!Process.WaitForExit(FfmpegDecodeExitSeconds, ReturnCode))
	{
		Process.Kill();
	}

	OutImage = MoveTemp(Frame);
	OutActualTimeSeconds = FrameTime;
	return true;
}

bool IsFfmpegReaderAvailable(FString& OutError)
{
	FString FfmpegPath;
	FString FfprobePath;
	return Ffmpeg::ResolveFfmpegExecutable(FfmpegPath, OutError)
		&& Ffmpeg::ResolveFfprobeExecutable(FfprobePath, OutError)
		&& Ffmpeg::CanLaunchFfmpegTool(FfmpegPath, OutError)
		&& Ffmpeg::CanLaunchFfmpegTool(FfprobePath, OutError);
}

TUniquePtr<IVideoFrameReader> CreateFfmpegVideoFrameReader()
{
	return MakeUnique<FFfmpegVideoFrameReader>(nullptr);
}

#if WITH_DEV_AUTOMATION_TESTS
TUniquePtr<IVideoFrameReader> CreateFfmpegVideoFrameReaderForTesting(TFunction<void(uint32 ProcessId)> OnProcessLaunched)
{
	return MakeUnique<FFfmpegVideoFrameReader>(MoveTemp(OnProcessLaunched));
}
#endif

} // namespace UE::MediaToolsetVideo

#else // PLATFORM_DESKTOP

namespace UE::MediaToolsetVideo
{
bool IsFfmpegReaderAvailable(FString& OutError)
{
	OutError = FString::Printf(TEXT("The ffmpeg video reader is not supported on %s: it launches ffmpeg and ffprobe as processes."), *FString(FPlatformProperties::IniPlatformName()));
	return false;
}

TUniquePtr<IVideoFrameReader> CreateFfmpegVideoFrameReader()
{
	return nullptr;
}

#if WITH_DEV_AUTOMATION_TESTS
TUniquePtr<IVideoFrameReader> CreateFfmpegVideoFrameReaderForTesting(TFunction<void(uint32 ProcessId)>)
{
	return nullptr;
}
#endif
} // namespace UE::MediaToolsetVideo

#endif // PLATFORM_DESKTOP
