// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Utils/CaptureExtractTimecode.h"

#include "Audio.h"
#include "Async/Async.h"
#include "CaptureManagerMediaRWModule.h"
#include "Misc/FileHelper.h"
#include "MediaPlaylist.h"
#include "Sound/SoundWaveTimecodeInfo.h"
#include "UObject/Package.h"
#include "Logging/LogMacros.h"
#include "IElectraPlayerPluginModule.h"
#include "IMediaPlayer.h"
#include "IMediaOptions.h"
#include "IMediaEventSink.h"
#include "IMediaTracks.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonSerializer.h"

#include "Utils/FFProbeFrameRateResolution.h"
#include "Utils/ParseTakeUtils.h"
#include "SmpteTimecodeUtils.h"

#include "Async/StopToken.h"
#include "ProcessRunner/ProcessRunner.h"

#define LOCTEXT_NAMESPACE "CaptureExtractTimecode"

DEFINE_LOG_CATEGORY_STATIC(LogCaptureExtractTimecode, Log, All);

namespace UE::CaptureManager::Private
{
static bool IsEncoderFFmpeg(const FString& InEncoderPath)
{
	// Get base filename without extension
	const FString EncoderFileName = FPaths::GetBaseFilename(InEncoderPath);
	return EncoderFileName.Equals(TEXT("ffmpeg"), ESearchCase::IgnoreCase);
}

static bool IsStopRequested(const FStopToken* InStopToken)
{
	return InStopToken != nullptr && InStopToken->IsStopRequested();
}

static FString GetFFprobePath(const FString& InEncoderPath)
{
	if (!IsEncoderFFmpeg(InEncoderPath))
	{
		return FString();
	}

	// Get base filename with extension: e.g ffmpeg.exe
	const FString EncoderFileName = FPaths::GetCleanFilename(InEncoderPath);
	const FString RootPath = FPaths::GetPath(InEncoderPath);
	const FString FFprobeFileName = EncoderFileName.Replace(TEXT("ffmpeg"), TEXT("ffprobe"), ESearchCase::IgnoreCase);
	const FString FFprobePath = RootPath / FFprobeFileName;
	return FFprobePath;
}

} // namespace UE::CaptureManager::Private

FCaptureExtractVideoInfo::FResult FCaptureExtractVideoInfo::Create(const FString& InFilePath, TOptional<UE::CaptureManager::Private::FFProbeCommand> InProbeCommand, const UE::CaptureManager::FStopToken* InStopToken)
{
	using namespace UE::CaptureManager;

	FCaptureExtractVideoInfo VideoInfoExtractor;

	FExtractResult Result = VideoInfoExtractor.ExtractInfo(InFilePath, InProbeCommand, InStopToken);

	if (Result.HasError())
	{
		return MakeError(Result.StealError());
	}

	UE_LOGF(LogCaptureExtractTimecode, Verbose, "Extracted timecode '%ls' from video file: %ls", *VideoInfoExtractor.GetTimecode().ToString(), *InFilePath);

	return MakeValue(MoveTemp(VideoInfoExtractor));
}

FFrameRate FCaptureExtractVideoInfo::GetFrameRate() const
{
	return FrameRate;
}

FTimecode FCaptureExtractVideoInfo::GetTimecode() const
{
	return TimecodeInfo.Timecode;
}

FFrameRate FCaptureExtractVideoInfo::GetTimecodeRate() const
{
	return TimecodeInfo.TimecodeRate;
}

bool FCaptureExtractVideoInfo::ContainsAudio() const
{
	return bContainsAudio;
}

float FCaptureExtractVideoInfo::GetAudioDurationSeconds() const
{
	return AudioDurationSeconds;
}

EMediaOrientation FCaptureExtractVideoInfo::GetVideoOrientation() const
{
	return VideoOrientation;
}

FCaptureExtractVideoInfo::FCaptureExtractVideoInfo()
	: FrameRate(1, 1)
{
}

FCaptureExtractVideoInfo::FExtractResult FCaptureExtractVideoInfo::ExtractInfo(const FString& InFilePath, TOptional<UE::CaptureManager::Private::FFProbeCommand> InProbeCommand, const UE::CaptureManager::FStopToken* InStopToken)
{
	using namespace UE::CaptureManager;
	using namespace UE::CaptureManager::Private;

	// Replace any backslashes to avoid escape code issues while logging the file path
	const FString FilePath = InFilePath.Replace(TEXT("\\"), TEXT("/"));
	if (FilePath.IsEmpty())
	{
		return MakeError(ECaptureExtractInfoError::InternalError);
	}

	if (InProbeCommand)
	{
		return ExtractInfoUsingFFProbe(InFilePath, *InProbeCommand, InStopToken);
	}
	else
	{
		// We gather audio duration via an audio reader if available and the format is supported.
		FMediaRWManager& MediaManager = FModuleManager::LoadModuleChecked<FCaptureManagerMediaRWModule>("CaptureManagerMediaRW").Get();
		TValueOrError<TUniquePtr<IAudioReader>, FText> AudioReaderResult = MediaManager.CreateAudioReader(InFilePath);
		if (AudioReaderResult.HasValue())
		{
			bContainsAudio = true;
			AudioDurationSeconds = static_cast<float>(AudioReaderResult.StealValue()->GetDuration().GetTotalSeconds());
		}

		// Frame rate, and timecode data is read from the electra player
		return ExtractInfoUsingElectraPlayer(InFilePath, InStopToken);
	}
}

FCaptureExtractVideoInfo::FExtractResult FCaptureExtractVideoInfo::ExtractInfoUsingElectraPlayer(const FString& InFilePath, const UE::CaptureManager::FStopToken* InStopToken)
{
	using namespace UE::CaptureManager;

	using FEventSinkResult = FExtractResult;
	TPromise<FExtractResult> EventSinkPromise;

	class FMediaEventSink : public IMediaEventSink
	{
	public:

		FMediaEventSink(TPromise<FEventSinkResult>& InPromise)
			: Promise(InPromise)
			, bReleased(false)
		{
		}

		virtual void ReceiveMediaEvent(EMediaEvent Event) override
		{
			if (bReleased)
			{
				return;
			}

			if (Event == EMediaEvent::MediaOpened)
			{
				Promise.SetValue(MakeValue());
			}
			else if (Event == EMediaEvent::MediaOpenFailed)
			{
				Promise.SetValue(MakeError(ECaptureExtractInfoError::UnableToOpenMedia));
			}
		}

		void Release()
		{
			bReleased = true;
		}

	private:

		TPromise<FEventSinkResult>& Promise;
		std::atomic_bool bReleased;

	} MediaEventSink(EventSinkPromise);

	IElectraPlayerPluginModule& ElectraModule = FModuleManager::LoadModuleChecked<IElectraPlayerPluginModule>("ElectraPlayerPlugin");

	TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> MediaPlayer = ElectraModule.CreatePlayer(MediaEventSink);
	if (!MediaPlayer)
	{
		FExtractResult Error = MakeError(ECaptureExtractInfoError::InternalError);
		EventSinkPromise.SetValue(Error);
		return Error;
	}

	ON_SCOPE_EXIT
	{
		MediaEventSink.Release();
		MediaPlayer->Close();
	};

	UDesiredPlayerMediaSource* MediaSource = NewObject<UDesiredPlayerMediaSource>();
	MediaSource->SetFilePath(InFilePath);

	FString FileUrl = TEXT("file://") + InFilePath;

	FMediaPlayerOptions PlayerOptions;
	PlayerOptions.SetAllAsOptional();
	PlayerOptions.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ParseTimecodeInfo(), FVariant());

	MediaPlayer->Open(FileUrl, MediaSource, &PlayerOptions);

	FString TimecodeString;
	FString TimecodeRateString;

	FDateTime EventWaitStart = FDateTime::Now();

	TFuture<FEventSinkResult> EventSinkFuture = EventSinkPromise.GetFuture();

	bool bMediaOpened = false;
	bool bStopRequested = false;

	while ((FDateTime::Now() - EventWaitStart).GetTotalSeconds() < TimeoutPeriod)
	{
		if (Private::IsStopRequested(InStopToken))
		{
			bStopRequested = true;
			break;
		}

		MediaPlayer->TickInput(0, 0);

		if (EventSinkFuture.WaitFor(FTimespan::FromMilliseconds(100.0f)))
		{
			FEventSinkResult Result = EventSinkFuture.Get();
			if (Result.HasError())
			{
				if (Private::IsStopRequested(InStopToken))
				{
					return MakeError(ECaptureExtractInfoError::Canceled);
				}

				return Result;
			}

			if (Private::IsStopRequested(InStopToken))
			{
				bStopRequested = true;
				break;
			}

			bMediaOpened = true;

			const FVariant Timecode = MediaPlayer->GetMediaInfo(UMediaPlayer::MediaInfoNameStartTimecodeValue.Resolve());
			if (!Timecode.IsEmpty())
			{
				TimecodeString = Timecode.GetValue<FString>();

				const FVariant TimecodeRate = MediaPlayer->GetMediaInfo(UMediaPlayer::MediaInfoNameStartTimecodeFrameRate.Resolve());
				if (!TimecodeRate.IsEmpty())
				{
					TimecodeRateString = TimecodeRate.GetValue<FString>();
				}
			}

			int32 Track = MediaPlayer->GetTracks().GetSelectedTrack(EMediaTrackType::Video);
			int32 Format = MediaPlayer->GetTracks().GetTrackFormat(EMediaTrackType::Video, Track);

			if (Track != INDEX_NONE && Format != INDEX_NONE)
			{
				FMediaVideoTrackFormat FormatInfo;
				MediaPlayer->GetTracks().GetVideoTrackFormat(Track, Format, FormatInfo);

				const double ReportedFrameRate = FormatInfo.FrameRate;
				FrameRate = UE::CaptureManager::ParseFrameRate(ReportedFrameRate);

				if (!FMath::IsNearlyEqual(ReportedFrameRate, FrameRate.AsDecimal(), 0.01))
				{
					UE_LOGF(LogCaptureExtractTimecode, Warning,
						"Electra reported frame rate %.3f fps for '%ls', which is not an exact whole or NTSC frame rate; using nearest %.3f fps. This may indicate variable-frame-rate media.",
						ReportedFrameRate, *FPaths::GetCleanFilename(InFilePath), FrameRate.AsDecimal());
				}
			}
			else
			{
				UE_LOGF(LogCaptureExtractTimecode, Warning, "Failed to obtain the frame rate");
			}

			break;
		}
	}

	// Check once more after the wait to catch cancellation concurrent with timeout expiry.
	bStopRequested = bStopRequested || Private::IsStopRequested(InStopToken);

	if (!bMediaOpened)
	{
		if (bStopRequested)
		{
			UE_LOGF(LogCaptureExtractTimecode, Log,
				"Cancellation was requested while waiting for '%ls' to open; stopped before the %d second media metadata extraction timeout elapsed.",
				*FPaths::GetCleanFilename(InFilePath), TimeoutPeriod);
		}
		else
		{
			UE_LOGF(LogCaptureExtractTimecode, Warning,
				"Timed out after %d seconds waiting for '%ls' to open. Timecode, frame rate, orientation, and embedded audio detection are unavailable for this file.",
				TimeoutPeriod, *FPaths::GetCleanFilename(InFilePath));
		}

		FExtractResult Error = MakeError(bStopRequested ? ECaptureExtractInfoError::Canceled : ECaptureExtractInfoError::InternalError);

		if (!EventSinkFuture.IsReady())
		{
			EventSinkPromise.SetValue(Error);
		}

		return Error;
	}

	if (Private::IsStopRequested(InStopToken))
	{
		return MakeError(ECaptureExtractInfoError::Canceled);
	}

	if (!TimecodeString.IsEmpty())
	{
		const TOptional<FTimecode> Timecode = FTimecode::ParseTimecode(*TimecodeString);
		if (!Timecode.IsSet())
		{
			UE_LOGF(LogCaptureExtractTimecode, Warning, "Failed to parse the timecode");
		}
		else
		{
			TimecodeInfo.Timecode = Timecode.GetValue();
		}
	}
	else
	{
		UE_LOGF(LogCaptureExtractTimecode, Warning, "Timecode has not been found");
	}

	if (!TimecodeRateString.IsEmpty())
	{
		TValueOrError<FFrameRate, UE::CaptureManager::ECaptureExtractInfoError> Result = ParseTimecodeRate(TimecodeRateString);
		if (Result.IsValid())
		{
			TimecodeInfo.TimecodeRate = Result.GetValue();
		}
	}
	else
	{
		UE_LOGF(LogCaptureExtractTimecode, Warning, "Timecode rate has not been found. Using video Frame rate as timecode rate");
		TimecodeInfo.TimecodeRate = FrameRate;
	}

	if (Private::IsStopRequested(InStopToken))
	{
		return MakeError(ECaptureExtractInfoError::Canceled);
	}

	return MakeValue();
}

FCaptureExtractVideoInfo::FExtractResult FCaptureExtractVideoInfo::ExtractInfoUsingFFProbe(const FString& InFilePath, const UE::CaptureManager::Private::FFProbeCommand& InProbeCommand, const UE::CaptureManager::FStopToken* InStopToken)
{
	using namespace UE::CaptureManager;
	using namespace UE::CaptureManager::Private;

	if (IsStopRequested(InStopToken))
	{
		UE_LOGF(LogCaptureExtractTimecode, Log,
			"Cancellation was requested before probing '%ls' with ffprobe; skipping the probe.",
			*FPaths::GetCleanFilename(InFilePath));

		return MakeError(ECaptureExtractInfoError::Canceled);
	}

	FProcessRunnerResult RunnerResult = InProbeCommand.Execute(InFilePath, TimeoutPeriod, InStopToken);

	if (!RunnerResult.HasValue())
	{
		if (RunnerResult.GetError() == EProcessRunnerError::Canceled)
		{
			return MakeError(ECaptureExtractInfoError::Canceled);
		}

		return MakeError(ECaptureExtractInfoError::InternalError);
	}

	TArray<uint8> CommandOutput = RunnerResult.StealValue();
	FString JsonString = FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(CommandOutput.GetData()), CommandOutput.Num());

	TSharedPtr<FJsonObject> JsonObject;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonString), JsonObject))
	{
		UE_LOGF(LogCaptureExtractTimecode, Error, "Failed to parse ffprobe output for file \"%ls\". Ensure ffprobe is up to date.", *FPaths::GetCleanFilename(InFilePath));
		return MakeError(ECaptureExtractInfoError::FailedToParseJson);
	}

	// Streams
	const TArray<TSharedPtr<FJsonValue>>* StreamsArray;
	if (JsonObject->TryGetArrayField(TEXT("streams"), StreamsArray))
	{
		for (const TSharedPtr<FJsonValue>& Value : *StreamsArray)
		{
			TSharedPtr<FJsonObject> StreamObject = Value->AsObject();
			if (StreamObject.IsValid())
			{
				FString CodecType;
				if (!StreamObject->TryGetStringField(TEXT("codec_type"), CodecType))
				{
					continue;
				}

				if (CodecType == TEXT("audio"))
				{
					// Audio Duration
					float Duration = 0.0;
					if (StreamObject->TryGetNumberField(TEXT("duration"), Duration))
					{
						bContainsAudio = true;
						AudioDurationSeconds = Duration;
					}
				}
				else if (CodecType == TEXT("video"))
				{
					auto ParseRationalField = [&StreamObject](const TCHAR* InField) -> TOptional<FFrameRate>
						{
							FString Value;
							return StreamObject->TryGetStringField(InField, Value) ? ParseFFProbeRational(Value) : TOptional<FFrameRate>();
						};

					const TOptional<FFrameRate> BaseRate = ParseRationalField(TEXT("r_frame_rate"));
					const TOptional<FFrameRate> AverageRate = ParseRationalField(TEXT("avg_frame_rate"));
					const TOptional<FFrameRate> TimeBase = ParseRationalField(TEXT("time_base"));

					const FResolvedFrameRate Resolved = ResolveFFProbeFrameRate(BaseRate, AverageRate);

					if (Resolved.Resolution != EFFProbeFrameRateResolution::NoRate)
					{
						FrameRate = Resolved.Rate;
					}

					const FString CleanFileName = FPaths::GetCleanFilename(InFilePath);

					switch (Resolved.Resolution)
					{
						case EFFProbeFrameRateResolution::BaseRateMissing:
							UE_LOGF(LogCaptureExtractTimecode, Warning,
								"No r_frame_rate found for '%ls'. Using avg_frame_rate %.3f fps.",
								*CleanFileName, FrameRate.AsDecimal());
							break;

						case EFFProbeFrameRateResolution::VariableFrameRate:
							UE_LOGF(LogCaptureExtractTimecode, Warning,
								"r_frame_rate %.3f fps for '%ls' is not a plausible capture rate (likely a variable-frame-rate timescale mistaken for the frame rate); using avg_frame_rate %.3f fps (time base %ls).",
								BaseRate->AsDecimal(),
								*CleanFileName,
								FrameRate.AsDecimal(),
								TimeBase.IsSet() ? *FString::Printf(TEXT("%d/%d"), TimeBase->Numerator, TimeBase->Denominator) : TEXT("unknown"));
							break;

						case EFFProbeFrameRateResolution::AmbiguousFrameRate:
							UE_LOGF(LogCaptureExtractTimecode, Warning,
								"r_frame_rate %.3f fps for '%ls' disagrees with avg_frame_rate %.3f fps (time base %ls) but is itself a plausible capture rate, so it is kept; if the source is running below its declared rate this may be wrong. Verify the frame rate on the resulting Capture Data.",
								BaseRate->AsDecimal(),
								*CleanFileName,
								AverageRate->AsDecimal(),
								TimeBase.IsSet() ? *FString::Printf(TEXT("%d/%d"), TimeBase->Numerator, TimeBase->Denominator) : TEXT("unknown"));
							break;

						case EFFProbeFrameRateResolution::NoRate:
							UE_LOGF(LogCaptureExtractTimecode, Warning,
								"No usable frame rate found in ffprobe output for '%ls'. Using default %.3f fps.",
								*CleanFileName, FrameRate.AsDecimal());
							break;

						case EFFProbeFrameRateResolution::BaseRateTrusted:
							// A trusted base rate above the plausibility ceiling reaches this point
							// only when it was too high to be plausible yet had no avg_frame_rate to
							// fall back to, so the resolver kept it verbatim - almost certainly a
							// collapsed variable-frame-rate timescale. Log it so a wrong rate is
							// diagnosable here; the asset-level gate downstream is what actually
							// flags and blocks it.
							if (FrameRate.AsDecimal() > PlausibleFrameRateCeilingFps)
							{
								UE_LOGF(LogCaptureExtractTimecode, Warning,
									"r_frame_rate %.3f fps for '%ls' exceeds %.0f fps and was trusted as the frame rate; if this is variable-frame-rate media the rate may be wrong. Verify the frame rate on the resulting Capture Data.",
									FrameRate.AsDecimal(), *CleanFileName, PlausibleFrameRateCeilingFps);
							}
							break;

						default:
							break;
					}

					TimecodeInfo.TimecodeRate = FrameRate;

					// Video Orientation
					int32 Rotation = 0;
					const TArray<TSharedPtr<FJsonValue>>* SideDataArrayPointer;
					if (StreamObject->TryGetArrayField(TEXT("side_data_list"), SideDataArrayPointer))
					{
						const TArray<TSharedPtr<FJsonValue>> SideDataArray = *SideDataArrayPointer;
						if (SideDataArray.Num() > 0)
						{
							const TSharedPtr<FJsonObject>* SideDataObjectPointer;
							if (SideDataArray[0]->TryGetObject(SideDataObjectPointer))
							{
								(*SideDataObjectPointer)->TryGetNumberField(TEXT("rotation"), Rotation);
							}
						}
					}
					switch (FMath::WrapExclusive(Rotation, 0, 360))
					{
						case 90:
							VideoOrientation = EMediaOrientation::CW90;
							break;
						case 180:
							VideoOrientation = EMediaOrientation::CW180;
							break;
						case 270:
							VideoOrientation = EMediaOrientation::CW270;
							break;
						default:
							VideoOrientation = EMediaOrientation::Original;
					}
					// Timecode
					const TSharedPtr<FJsonObject>* TagsObject;
					if (StreamObject->TryGetObjectField(TEXT("tags"), TagsObject))
					{
						FString TimecodeString;
						if ((*TagsObject)->TryGetStringField(TEXT("timecode"), TimecodeString))
						{
							TOptional<FTimecode> TimecodeOpt = FTimecode::ParseTimecode(TimecodeString);
							if (TimecodeOpt.IsSet())
							{
								TimecodeInfo.Timecode = TimecodeOpt.GetValue();
							}
							else
							{
								UE_LOGF(LogCaptureExtractTimecode, Error, "Failed to parse the timecode string %ls", *TimecodeString);
								return MakeError(ECaptureExtractInfoError::UnableToParseTimecode);
							}
						}
					}
				}
			}
		}
	}

	// If we fail to obtain timecode from the video stream, we are searching in the format object
	if (TimecodeInfo.Timecode == FTimecode())
	{
		// Timecode
		const TSharedPtr<FJsonObject>* FormatObject;
		if (JsonObject->TryGetObjectField(TEXT("format"), FormatObject))
		{
			const TSharedPtr<FJsonObject>* TagsObject;
			if ((*FormatObject)->TryGetObjectField(TEXT("tags"), TagsObject))
			{
				FString TimecodeString;
				if ((*TagsObject)->TryGetStringField(TEXT("timecode"), TimecodeString))
				{
					TOptional<FTimecode> TimecodeOpt = FTimecode::ParseTimecode(TimecodeString);
					if (TimecodeOpt.IsSet())
					{
						TimecodeInfo.Timecode = TimecodeOpt.GetValue();
					}
					else
					{
						UE_LOGF(LogCaptureExtractTimecode, Error, "Failed to parse the timecode string %ls", *TimecodeString);
						return MakeError(ECaptureExtractInfoError::UnableToParseTimecode);
					}
				}
			}
		}
	}

	return MakeValue();
}

TValueOrError<FFrameRate, UE::CaptureManager::ECaptureExtractInfoError> FCaptureExtractVideoInfo::ParseTimecodeRate(FString TimecodeRateString)
{
	using namespace UE::CaptureManager;

	if (TimecodeRateString.IsEmpty())
	{
		return MakeError(ECaptureExtractInfoError::TimecodeRateNotFound);
	}
	else
	{
		// TimecodeRateString is made out of FFrameRate::ToPrettyText()
		// It could be "{0} fps" or "{0} s"

		FFrameRate TimecodeRate;

		FString Left;
		FString Right;
		TimecodeRateString.Split(" ", &Left, &Right);

		double Number = FCString::Atoi(*Left);
		uint32 IntNumber;
		uint32 Multiplier = 1;


		for (; Multiplier <= 10000; Multiplier *= 10)
		{
			double TmpNumber = Number * Multiplier;
			IntNumber = FMath::RoundToInt32(TmpNumber);
			if (FMath::Abs(TmpNumber - IntNumber) < 0.01)
			{
				break;
			}
		}

		uint32 Nominator = 0;
		uint32 Denominator = 0;

		if (Right == "fps")
		{
			Nominator = IntNumber;
			Denominator = Multiplier;
		}
		else if (Right == "s")
		{
			Nominator = Multiplier;
			Denominator = IntNumber;
		}

		TimecodeRate = FFrameRate(Nominator, Denominator);

		return MakeValue(TimecodeRate);
	}
}

FCaptureExtractAudioTimecode::FCaptureExtractAudioTimecode(const FString& InFilePath)
	: FilePath(InFilePath)
{
}

FCaptureExtractAudioTimecode::FTimecodeInfoResult FCaptureExtractAudioTimecode::Extract()
{
	return ExtractTimecodeFromBroadcastWaveFormat(FFrameRate());
}

FCaptureExtractAudioTimecode::FTimecodeInfoResult FCaptureExtractAudioTimecode::Extract(FFrameRate InFrameRate)
{
	using namespace UE::CaptureManager;

	check(!FilePath.IsEmpty());

	FTimecodeInfoResult Result = MakeError(ECaptureExtractInfoError::UnhandledMedia);

	FString FileExtension = FPaths::GetExtension(FilePath);
	if (FileExtension == "wav")
	{
		// Convert timecode rate to SMPTE timecode rate
		FFrameRate TimecodeRate = UE::CaptureData::EstimateSmpteTimecodeRate(InFrameRate);
		Result = ExtractTimecodeFromBroadcastWaveFormat(TimecodeRate);
	}

	if (Result.HasValue())
	{
		UE_LOGF(LogCaptureExtractTimecode, Verbose, "Extracted timecode '%ls' from audio file: %ls", *Result.GetValue().Timecode.ToString(), *FilePath);
	}
	else
	{
		UE_LOGF(LogCaptureExtractTimecode, Log, "Timecode not found for audio file: %ls", *FilePath);
	}

	return Result;
}

FCaptureExtractAudioTimecode::FTimecodeInfoResult FCaptureExtractAudioTimecode::ExtractTimecodeFromBroadcastWaveFormat(FFrameRate InTimecodeRate)
{
	using namespace UE::CaptureManager;

	TArray<uint8> WAVData;
	if (FFileHelper::LoadFileToArray(WAVData, *FilePath))
	{
		FWaveModInfo WAVInfo;
		if (WAVInfo.ReadWaveInfo(WAVData.GetData(), WAVData.Num()))
		{
			if (WAVInfo.TimecodeInfo.IsValid())
			{
				FSoundWaveTimecodeInfo TimecodeInfo = *WAVInfo.TimecodeInfo.Get();
				const double NumSecondsSinceMidnight = TimecodeInfo.GetNumSecondsSinceMidnight();

				FFrameRate TimecodeRate = TimecodeInfo.TimecodeRate;
				const bool bTimecodeRateIsSampleRate = TimecodeRate == FFrameRate(TimecodeInfo.NumSamplesPerSecond, 1);
				if (bTimecodeRateIsSampleRate)
				{
					UE_LOGF(
						LogCaptureExtractTimecode,
						Log,
						"Embedded timecode rate is %.2f fps (the sample rate). "
						"This usually indicates there is no timecode rate information in the wav file: %ls",
						TimecodeInfo.TimecodeRate.AsDecimal(),
						*FilePath
					);

					if (InTimecodeRate != FFrameRate())
					{
						// Use the provided timecode rate instead
						TimecodeRate = InTimecodeRate;

						UE_LOGF(
							LogCaptureExtractTimecode,
							Log,
							"Taking the embedded audio timecode but estimating an SMPTE audio timecode rate. "
							"Timecode rate for %ls set to %.2f",
							*FilePath,
							TimecodeRate.AsDecimal()
						);
					}
				}

				FTimecode AudioTimecode = FTimecode(NumSecondsSinceMidnight, TimecodeRate, TimecodeInfo.bTimecodeIsDropFrame, /* InbRollover = */ true);
				FTimecodeInfo TimecodeAndRate
				{
					.Timecode = MoveTemp(AudioTimecode),
					.TimecodeRate = MoveTemp(TimecodeRate)
				};

				return MakeValue(MoveTemp(TimecodeAndRate));
			}
		}
	}

	return MakeError(ECaptureExtractInfoError::TimecodeNotFound);
}

namespace UE::CaptureManager::Private
{

FFProbeCommand::FFProbeCommand(FString InFfmpegPath) :
	ProbePath(GetFFprobePath(InFfmpegPath))
{
}

FProcessRunnerResult FFProbeCommand::Execute(const FString& InFilePath, int32 InTimeoutSeconds, const FStopToken* InStopToken) const
{
	static constexpr TCHAR ArgsFmt[] = TEXT("-v error -show_entries stream=codec_type,r_frame_rate,avg_frame_rate,time_base,duration:format_tags=timecode:stream_side_data=rotation:stream_tags=timecode -of json \"{0}\"");

	if (!FPaths::FileExists(ProbePath))
	{
		UE_LOGF(LogCaptureExtractTimecode, Warning, "Could not extract timecode for '%ls' using ffprobe. ffprobe could not be found at path '%ls'. ffprobe is expected to be found in the same directory as ffmpeg.", *InFilePath, *ProbePath);
		return MakeError(EProcessRunnerError::LaunchFailed);
	}

	const FString Args = FString::Format(ArgsFmt, { InFilePath });
	return FProcessRunner::Run(ProbePath, Args, InStopToken, InTimeoutSeconds);
}

}

#undef LOCTEXT_NAMESPACE
