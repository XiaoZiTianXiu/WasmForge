// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerInspectionTools.h"

#include "Results/CaptureManagerInspectionAsyncResult.h"
#include "Results/CaptureManagerFrameReadAsyncResult.h"
#include "CaptureManagerIngestBlueprintLibrary.h"

#include "CaptureManagerTakeMetadata.h"
#include "CaptureData.h"
#include "ImgMediaSource.h"
#include "Sound/SoundWave.h"
#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Utils/ParseTakeUtils.h"

#include "CaptureManagerExtractionConfig.h"
#include "CaptureManagerFileExtensions.h"
#include "LiveLinkFaceMetadataExtractor.h"
#include "MonoVideoMetadataExtractor.h"
#include "StereoVideoMetadataExtractor.h"
#include "TakeArchiveMetadataExtractor.h"
#include "Settings/CaptureManagerEditorSettings.h"
#include "ImageSequenceUtils.h"
#include "SoundWaveTimecodeUtils.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "Misc/FileHelper.h"

namespace UE::CaptureManager::Private
{

constexpr int32 MaxStreams = 64;
constexpr int32 MaxFindings = 64;
constexpr int32 MaxOrdinaryFindings = MaxFindings - 1;
constexpr int32 MaxCalibrations = 16;
constexpr double MinimumFrameRate = 1.0;
constexpr double MaximumFrameRate = 480.0;
constexpr double FrameRateEpsilon = 0.0005;


// Templated because the pre-ingest and post-ingest results are distinct reflected structs that
// share no base class; both expose a bounded Findings array with the same element type.
template <typename InspectionType>
static void AddFindingsTruncatedMarker(InspectionType& OutInspection)
{
	if (OutInspection.Findings.Num() < MaxFindings)
	{
		OutInspection.Findings.AddDefaulted();
	}

	FCaptureManagerInspectionFinding& Finding = OutInspection.Findings[MaxFindings - 1];
	Finding.Severity = ECaptureManagerFindingSeverity::Error;
	Finding.Kind = ECaptureManagerFindingKind::TruncatedEvidence;
	Finding.Field = ECaptureManagerInspectedField::None;
	Finding.Message = TEXT("The findings list reached its cap; additional findings were omitted.");
}

template <typename InspectionType>
static void AddTruncationFinding(
	InspectionType& OutInspection,
	ECaptureManagerInspectedField Field,
	const FString& Message,
	ECaptureManagerFindingSeverity Severity)
{
	if (OutInspection.Findings.Num() >= MaxOrdinaryFindings)
	{
		AddFindingsTruncatedMarker(OutInspection);
		return;
	}

	FCaptureManagerInspectionFinding& Finding = OutInspection.Findings.AddDefaulted_GetRef();
	Finding.Severity = Severity;
	Finding.Kind = ECaptureManagerFindingKind::TruncatedEvidence;
	Finding.Field = Field;
	Finding.Message = Message;
}

template <typename InspectionType>
static void AddFinding(
	InspectionType& OutInspection,
	ECaptureManagerFindingSeverity Severity,
	ECaptureManagerFindingKind Kind,
	ECaptureManagerInspectedField Field,
	const FString& CameraName,
	const FString& Message)
{
	if (OutInspection.Findings.Num() >= MaxOrdinaryFindings)
	{
		AddFindingsTruncatedMarker(OutInspection);
		return;
	}

	FCaptureManagerInspectionFinding& Finding = OutInspection.Findings.AddDefaulted_GetRef();
	Finding.Severity = Severity;
	Finding.Kind = Kind;
	Finding.Field = Field;
	Finding.CameraName = CameraName;
	Finding.Message = Message;
}

static bool IsValidFrameRate(const FFrameRate& Rate)
{
	return Rate.Numerator > 0 && Rate.Denominator > 0;
}

static double ToDouble(const FFrameRate& Rate)
{
	return IsValidFrameRate(Rate) ? static_cast<double>(Rate.Numerator) / static_cast<double>(Rate.Denominator) : 0.0;
}

static bool AreRatesEqual(const FFrameRate& Left, const FFrameRate& Right)
{
	if (!IsValidFrameRate(Left) || !IsValidFrameRate(Right))
	{
		return false;
	}

	return static_cast<int64>(Left.Numerator) * Right.Denominator == static_cast<int64>(Right.Numerator) * Left.Denominator;
}

static bool IsNtscFamilyRate(const FFrameRate& Rate)
{
	if (!IsValidFrameRate(Rate))
	{
		return false;
	}

	static const FFrameRate NtscRates[] =
	{
		FFrameRate(24000, 1001),
		FFrameRate(30000, 1001),
		FFrameRate(60000, 1001)
	};

	for (const FFrameRate& NtscRate : NtscRates)
	{
		if (AreRatesEqual(Rate, NtscRate))
		{
			return true;
		}
	}

	return false;
}

static bool IsPlausibleFrameRate(const FFrameRate& Rate)
{
	const double Value = ToDouble(Rate);
	return Value >= MinimumFrameRate && Value <= MaximumFrameRate;
}

static bool LooksLikeTimebase(const FFrameRate& Rate)
{
	return Rate.Numerator == 1 && Rate.Denominator >= 1000;
}

/**
 * Whether a stream category is media that some ingest route can actually consume.
 *
 * Every enumerator is listed and there is deliberately no default case, so adding a category to
 * ECaptureManagerMediaCategory fails the -Wswitch check here instead of silently defaulting to
 * not-ingestable. Video was previously omitted from this set, which made every take backed by a real
 * video file report bIngestable false while SuggestedRoute simultaneously named MonoVideo or
 * StereoVideo.
 */
static bool IsIngestableMediaCategory(ECaptureManagerMediaCategory MediaCategory)
{
	switch (MediaCategory)
	{
	case ECaptureManagerMediaCategory::Video:
	case ECaptureManagerMediaCategory::ImageSequence:
	case ECaptureManagerMediaCategory::Depth:
	case ECaptureManagerMediaCategory::Audio:
		return true;

	// Calibration is a supporting file rather than a camera stream, and Unknown means the route could
	// not classify the media at all. Neither can be ingested on its own.
	case ECaptureManagerMediaCategory::Calibration:
	case ECaptureManagerMediaCategory::Unknown:
		return false;
	}

	return false;
}

static void SetFrameRate(
	FFrameRate& OutField,
	float RawRate,
	FCaptureManagerCapturedTakeInspection& OutInspection,
	ECaptureManagerInspectedField Field,
	const FString& CameraName)
{
	if (!FMath::IsFinite(RawRate) || RawRate <= 0.0f)
	{
		OutField = FFrameRate(0, 1000);
		AddFinding(OutInspection, ECaptureManagerFindingSeverity::Error, ECaptureManagerFindingKind::MissingMandatoryMetadata, Field, CameraName, TEXT("Frame rate is mandatory but missing or non-positive."));
		return;
	}

	OutField = ParseFrameRate(static_cast<double>(RawRate));
	if (!IsValidFrameRate(OutField))
	{
		AddFinding(OutInspection, ECaptureManagerFindingSeverity::Error, ECaptureManagerFindingKind::InvalidValue, Field, CameraName, FString::Printf(TEXT("Frame rate %.9g cannot be represented as a valid rational frame rate."), RawRate));
		return;
	}

	if (OutField.Numerator == 60000 && OutField.Denominator == 1)
	{
		AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::ImplausibleValue, Field, CameraName, TEXT("Frame rate is 60000/1, which is the default-constructed FFrameRate rather than a captured rate."));
	}
	else if (LooksLikeTimebase(OutField) || !IsPlausibleFrameRate(OutField))
	{
		AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::ImplausibleValue, Field, CameraName, FString::Printf(TEXT("Frame rate %.9g is implausible for captured media."), RawRate));
	}

	if (FMath::Abs(ToDouble(OutField) - static_cast<double>(RawRate)) > FrameRateEpsilon)
	{
		AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::ImplausibleValue, Field, CameraName, FString::Printf(TEXT("Frame rate %.9g was reconstructed as %d/%d; the source float loses rational precision."), RawRate, OutField.Numerator, OutField.Denominator));
	}
}

static bool ParseTimecodeText(const FString& Text, FTimecode& OutTimecode)
{
	OutTimecode = ParseTimecode(Text);
	return OutTimecode.Hours >= 0 && OutTimecode.Minutes >= 0 && OutTimecode.Minutes < 60 && OutTimecode.Seconds >= 0 && OutTimecode.Seconds < 60 && OutTimecode.Frames >= 0;
}

static void SetTimecode(
	FTimecode& OutField,
	const TOptional<FString>& Source,
	ECaptureManagerMediaCategory MediaCategory,
	FCaptureManagerCapturedTakeInspection& OutInspection,
	const FString& CameraName)
{
	if (!Source.IsSet() || Source.GetValue().IsEmpty())
	{
		if (MediaCategory == ECaptureManagerMediaCategory::ImageSequence)
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Info, ECaptureManagerFindingKind::ImageSequenceTimecodeAbsent, ECaptureManagerInspectedField::StartTimecode, CameraName, TEXT("Image sequences normally have no embedded start timecode."));
		}
		else
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Error, ECaptureManagerFindingKind::MissingMandatoryMetadata, ECaptureManagerInspectedField::StartTimecode, CameraName, TEXT("Start timecode is mandatory but missing."));
		}
		return;
	}

	if (!ParseTimecodeText(Source.GetValue(), OutField))
	{
		AddFinding(OutInspection, ECaptureManagerFindingSeverity::Error, ECaptureManagerFindingKind::InvalidValue, ECaptureManagerInspectedField::StartTimecode, CameraName, FString::Printf(TEXT("Start timecode '%s' is malformed or has invalid components."), *Source.GetValue()));
		return;
	}
}

static ECaptureManagerInspectionOrientation ConvertOrientation(FTakeMetadata::FVideo::EOrientation Orientation)
{
	switch (Orientation)
	{
	case FTakeMetadata::FVideo::EOrientation::Original:
		return ECaptureManagerInspectionOrientation::Original;
	case FTakeMetadata::FVideo::EOrientation::CW90:
		return ECaptureManagerInspectionOrientation::CW90;
	case FTakeMetadata::FVideo::EOrientation::CW180:
		return ECaptureManagerInspectionOrientation::CW180;
	case FTakeMetadata::FVideo::EOrientation::CW270:
		return ECaptureManagerInspectionOrientation::CW270;
	default:
		return ECaptureManagerInspectionOrientation::Unknown;
	}
}

static void PopulateAudioStream(
	FCaptureManagerCapturedTakeInspection& OutInspection,
	const FTakeMetadata::FAudio& Audio,
	bool& bOutStreamsTruncated)
{
	if (OutInspection.Streams.Num() >= MaxStreams)
	{
		bOutStreamsTruncated = true;
		AddTruncationFinding(OutInspection, ECaptureManagerInspectedField::Audio, TEXT("Stream list reached its cap; additional audio streams were omitted."), ECaptureManagerFindingSeverity::Error);
		return;
	}

	FCaptureManagerInspectionStream& Stream = OutInspection.Streams.AddDefaulted_GetRef();
	Stream.CameraName = Audio.Name;
	Stream.MediaCategory = ECaptureManagerMediaCategory::Audio;
	Stream.FilePath = Audio.Path;
	Stream.Format = FPaths::GetExtension(Audio.Path);
	if (Audio.TimecodeRate.IsSet())
	{
		Stream.FrameRate = ParseFrameRate(static_cast<double>(Audio.TimecodeRate.GetValue()));
	}
	if (Audio.TimecodeStart.IsSet() && !ParseTimecodeText(Audio.TimecodeStart.GetValue(), Stream.StartTimecode))
	{
		AddFinding(
			OutInspection,
			ECaptureManagerFindingSeverity::Error,
			ECaptureManagerFindingKind::InvalidValue,
			ECaptureManagerInspectedField::StartTimecode,
			Audio.Name,
			FString::Printf(
				TEXT("Start timecode '%s' is malformed or has invalid components."),
				*Audio.TimecodeStart.GetValue()));
	}
}

static void PopulateVideoStream(
	FCaptureManagerCapturedTakeInspection& OutInspection,
	const FTakeMetadata::FVideo& Video,
	bool& bOutStreamsTruncated)
{
	if (OutInspection.Streams.Num() >= MaxStreams)
	{
		bOutStreamsTruncated = true;
		AddTruncationFinding(OutInspection, ECaptureManagerInspectedField::CandidateStreams, TEXT("Stream list reached its cap; additional streams were omitted."), ECaptureManagerFindingSeverity::Error);
		return;
	}

	FCaptureManagerInspectionStream& Stream = OutInspection.Streams.AddDefaulted_GetRef();
	Stream.CameraName = Video.Name;
	Stream.FilePath = Video.Path;
	Stream.MediaCategory = Video.PathType.IsSet() && Video.PathType.GetValue() == FTakeMetadata::FVideo::EPathType::Folder
		? ECaptureManagerMediaCategory::ImageSequence
		: ECaptureManagerMediaCategory::Video;
	Stream.Format = Video.Format;
	SetFrameRate(Stream.FrameRate, Video.FrameRate, OutInspection, ECaptureManagerInspectedField::FrameRate, Video.Name);
	SetTimecode(Stream.StartTimecode, Video.TimecodeStart, Stream.MediaCategory, OutInspection, Video.Name);
	if (Video.FrameWidth.IsSet() && Video.FrameHeight.IsSet())
	{
		Stream.FrameWidth = static_cast<int32>(Video.FrameWidth.GetValue());
		Stream.FrameHeight = static_cast<int32>(Video.FrameHeight.GetValue());
	}
	if (Video.FramesCount.IsSet())
	{
		Stream.FrameCount = Video.FramesCount.GetValue();
	}
	if (Video.Orientation.IsSet())
	{
		Stream.Orientation = ConvertOrientation(Video.Orientation.GetValue());
	}
}

template <typename InspectionType>
static void CheckCrossCameraConsistency(InspectionType& OutInspection)
{
	TArray<int32> CameraIndices;
	for (int32 Index = 0; Index < OutInspection.Streams.Num(); ++Index)
	{
		if (OutInspection.Streams[Index].MediaCategory == ECaptureManagerMediaCategory::Video
			|| OutInspection.Streams[Index].MediaCategory == ECaptureManagerMediaCategory::ImageSequence)
		{
			CameraIndices.Add(Index);
		}
	}

	if (CameraIndices.Num() == 0)
	{
		return;
	}

	int32 ZeroTimecodeCount = 0;
	for (const int32 CameraIndex : CameraIndices)
	{
		if (OutInspection.Streams[CameraIndex].StartTimecode == FTimecode())
		{
			++ZeroTimecodeCount;
		}
	}
	if (ZeroTimecodeCount == CameraIndices.Num())
	{
		AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::ImplausibleValue, ECaptureManagerInspectedField::StartTimecode, FString(), TEXT("Every camera stream starts at 00:00:00:00, so the take carries no usable synchronization timecode."));
	}
	else if (ZeroTimecodeCount > 0)
	{
		AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::TimecodeMismatch, ECaptureManagerInspectedField::StartTimecode, FString(), TEXT("Some camera streams carry a start timecode while others start at 00:00:00:00; the cameras cannot be aligned."));
	}

	const auto& Reference = OutInspection.Streams[CameraIndices[0]];
	for (int32 Position = 1; Position < CameraIndices.Num(); ++Position)
	{
		const int32 Index = CameraIndices[Position];
		const auto& Current = OutInspection.Streams[Index];
		if (Current.MediaCategory != ECaptureManagerMediaCategory::Video
			&& Current.MediaCategory != ECaptureManagerMediaCategory::ImageSequence)
		{
			continue;
		}
		if (!AreRatesEqual(Reference.FrameRate, Current.FrameRate))
		{
			const bool bNtscMismatch = IsNtscFamilyRate(Reference.FrameRate) != IsNtscFamilyRate(Current.FrameRate);
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, bNtscMismatch ? ECaptureManagerFindingKind::NtscFamilyMismatch : ECaptureManagerFindingKind::RateMismatch, ECaptureManagerInspectedField::FrameRate, Current.CameraName, TEXT("Camera frame rates disagree; stereo cameras must share a rational frame rate."));
		}

		if (Reference.StartTimecode != FTimecode()
			&& Current.StartTimecode != FTimecode()
			&& Reference.StartTimecode != Current.StartTimecode)
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::TimecodeMismatch, ECaptureManagerInspectedField::StartTimecode, Current.CameraName, TEXT("Camera start timecodes disagree."));
		}

		if (Reference.FrameWidth != Current.FrameWidth || Reference.FrameHeight != Current.FrameHeight)
		{
			const ECaptureManagerFindingSeverity Severity = CameraIndices.Num() == 2 ? ECaptureManagerFindingSeverity::Error : ECaptureManagerFindingSeverity::Warning;
			AddFinding(OutInspection, Severity, ECaptureManagerFindingKind::CrossCameraInconsistency, ECaptureManagerInspectedField::Resolution, Current.CameraName, TEXT("Camera resolutions disagree."));
		}
	}
}

/** Number of path separators in Path, used as a cheap directory-depth proxy for FindMetadataFile. */
static int32 CountPathSeparators(const FString& Path)
{
	int32 Count = 0;
	for (const TCHAR Char : Path)
	{
		if (Char == TEXT('/') || Char == TEXT('\\'))
		{
			++Count;
		}
	}
	return Count;
}

static bool FindMetadataFile(const FString& InputPath, FString& OutMetadataFile)
{
	if (FPaths::FileExists(InputPath))
	{
		OutMetadataFile = InputPath;
		return true;
	}

	if (!FPaths::DirectoryExists(InputPath))
	{
		return false;
	}

	TArray<FString> Files;
	IFileManager::Get().FindFilesRecursive(Files, *InputPath, TEXT("*.json"), true, false);

	// Prefer the shallowest match first: a manifest directly under InputPath is the intended one, and
	// a same-named file in a nested subdirectory (e.g. take/audio/take.json) must not shadow it just
	// because its full path sorts earlier alphabetically. Alphabetical order only breaks ties within
	// the same depth, for deterministic results.
	Files.Sort([](const FString& A, const FString& B)
	{
		const int32 DepthA = CountPathSeparators(A);
		const int32 DepthB = CountPathSeparators(B);
		return DepthA != DepthB ? DepthA < DepthB : A < B;
	});

	for (const FString& File : Files)
	{
		if (FPaths::GetCleanFilename(File).Equals(TEXT("take.json"), ESearchCase::IgnoreCase) || FPaths::GetCleanFilename(File).Equals(TEXT("metadata.json"), ESearchCase::IgnoreCase))
		{
			OutMetadataFile = File;
			return true;
		}
	}

	return false;
}

static bool ParseTake(const FString& MetadataFile, FTakeMetadata& OutMetadata, FText& OutErrorMessage)
{
	FTakeMetadataParser Parser;
	TValueOrError<FTakeMetadata, FTakeMetadataParserError> Result = Parser.Parse(MetadataFile);
	if (const FTakeMetadataParserError* Error = Result.TryGetError())
	{
		OutErrorMessage = Error->Message;
		return false;
	}

	OutMetadata = Result.StealValue();
	return true;
}

/**
 * The classified reason one ingest route rejected the take. Each extractor reports a distinct error
 * enumerator with a distinct user fix, so the reason is preserved per attempted route rather than
 * collapsed into the single call-level error code.
 */
struct FRouteFailure
{
	ECaptureManagerFindingKind Kind = ECaptureManagerFindingKind::RouteFailure;
	ECaptureManagerInspectedField Field = ECaptureManagerInspectedField::TakePath;
	FString Message;
};

static FRouteFailure DescribeLiveLinkFaceError(ELiveLinkFaceExtractionError Error)
{
	switch (Error)
	{
	case ELiveLinkFaceExtractionError::DirectoryNotFound:
		return { ECaptureManagerFindingKind::RouteFailure, ECaptureManagerInspectedField::TakePath, TEXT("The Live Link Face capture directory does not exist. Run ScanForTakes to list valid take directories.") };
	case ELiveLinkFaceExtractionError::MetadataFileNotFound:
		return { ECaptureManagerFindingKind::RouteFailure, ECaptureManagerInspectedField::DirectoryEntries, TEXT("The Live Link Face directory contains no .cptake archive or legacy metadata file. Re-export the take from Live Link Face.") };
	case ELiveLinkFaceExtractionError::MetadataFormatNotRecognized:
		return { ECaptureManagerFindingKind::ExtractionFailure, ECaptureManagerInspectedField::TakePath, TEXT("The Live Link Face metadata file was found but could not be parsed. Re-export the take; do not infer field values from defaults.") };
	case ELiveLinkFaceExtractionError::MultipleMetadataFilesFound:
		return { ECaptureManagerFindingKind::RouteFailure, ECaptureManagerInspectedField::DirectoryEntries, TEXT("The Live Link Face directory contains more than one .cptake archive. Pass the path of a single archive instead of the directory.") };
	default:
		return { ECaptureManagerFindingKind::ExtractionFailure, ECaptureManagerInspectedField::TakePath, TEXT("The Live Link Face extractor rejected the take for an unrecognized reason. Preserve the raw diagnostic for engineering escalation.") };
	}
}

static FRouteFailure DescribeStereoVideoError(EStereoVideoExtractionError Error)
{
	switch (Error)
	{
	case EStereoVideoExtractionError::VideoANotFound:
	case EStereoVideoExtractionError::VideoBNotFound:
		return { ECaptureManagerFindingKind::RouteFailure, ECaptureManagerInspectedField::CandidateStreams, TEXT("One of the two discovered stereo video paths no longer exists. Confirm both camera files are present under the take directory.") };
	case EStereoVideoExtractionError::UnsupportedVideoFormatA:
	case EStereoVideoExtractionError::UnsupportedVideoFormatB:
		return { ECaptureManagerFindingKind::Unsupported, ECaptureManagerInspectedField::MediaFormat, TEXT("One of the two stereo cameras is neither a supported video file nor an image sequence directory. Transcode it to a supported container.") };
	case EStereoVideoExtractionError::VideoTypeMismatch:
		return { ECaptureManagerFindingKind::RouteFailure, ECaptureManagerInspectedField::StereoPairing, TEXT("The stereo pair mixes a video file with an image sequence directory. Both cameras must be the same kind of media.") };
	case EStereoVideoExtractionError::AudioFileNotFound:
		return { ECaptureManagerFindingKind::RouteFailure, ECaptureManagerInspectedField::Audio, TEXT("A discovered audio file could not be opened. Remove or restore the audio file under the take directory.") };
	case EStereoVideoExtractionError::CalibrationFileNotFound:
		return { ECaptureManagerFindingKind::RouteFailure, ECaptureManagerInspectedField::Calibration, TEXT("The discovered calibration file could not be opened. Remove or restore the calibration file under the take directory.") };
	case EStereoVideoExtractionError::CalibrationFormatUnrecognized:
		return { ECaptureManagerFindingKind::ExtractionFailure, ECaptureManagerInspectedField::Calibration, TEXT("The calibration file was found but its format could not be detected. Supply a supported calibration file, or remove it and calibrate separately.") };
	default:
		return { ECaptureManagerFindingKind::ExtractionFailure, ECaptureManagerInspectedField::TakePath, TEXT("The stereo video extractor rejected the take for an unrecognized reason. Preserve the raw diagnostic for engineering escalation.") };
	}
}

static FRouteFailure DescribeMonoVideoError(EMonoVideoExtractionError Error)
{
	switch (Error)
	{
	case EMonoVideoExtractionError::VideoFileNotFound:
		return { ECaptureManagerFindingKind::RouteFailure, ECaptureManagerInspectedField::CandidateStreams, TEXT("The discovered video path no longer exists. Confirm the camera file is present under the take directory.") };
	case EMonoVideoExtractionError::UnsupportedVideoFormat:
		return { ECaptureManagerFindingKind::Unsupported, ECaptureManagerInspectedField::MediaFormat, TEXT("The discovered media is neither a supported video file nor an image sequence directory. Transcode it to a supported container.") };
	case EMonoVideoExtractionError::AudioFileNotFound:
		return { ECaptureManagerFindingKind::RouteFailure, ECaptureManagerInspectedField::Audio, TEXT("A discovered audio file could not be opened. Remove or restore the audio file under the take directory.") };
	default:
		return { ECaptureManagerFindingKind::ExtractionFailure, ECaptureManagerInspectedField::TakePath, TEXT("The mono video extractor rejected the take for an unrecognized reason. Preserve the raw diagnostic for engineering escalation.") };
	}
}

static FRouteFailure DescribeTakeArchiveError(ETakeArchiveExtractionError Error)
{
	switch (Error)
	{
	case ETakeArchiveExtractionError::MetadataFileNotFound:
		return { ECaptureManagerFindingKind::RouteFailure, ECaptureManagerInspectedField::TakePath, TEXT("The archive contains no readable take metadata file. Re-export the archive from the capture device.") };
	case ETakeArchiveExtractionError::MetadataFormatNotRecognized:
		return { ECaptureManagerFindingKind::ExtractionFailure, ECaptureManagerInspectedField::TakePath, TEXT("The archive metadata file was found but could not be parsed. Repair or re-export the archive; do not infer field values from defaults.") };
	default:
		return { ECaptureManagerFindingKind::ExtractionFailure, ECaptureManagerInspectedField::TakePath, TEXT("The archive extractor rejected the take for an unrecognized reason. Preserve the raw diagnostic for engineering escalation.") };
	}
}

/**
 * Records why one route rejected the take. TValueOrError has a third state that is neither a value nor
 * an error, so !IsValid() alone does not guarantee an error is present and GetError() asserts when it is
 * absent. The error is therefore fetched with TryGetError(), and a missing one degrades to an escalation
 * message rather than tripping an assert on a path that is already failing.
 */
template <typename ErrorType, typename DescribeFunctorType>
static void RecordRouteFailure(const TValueOrError<FTakeMetadata, ErrorType>& Result, DescribeFunctorType&& Describe, TArray<FRouteFailure>& OutFailures)
{
	if (const ErrorType* Error = Result.TryGetError())
	{
		OutFailures.Add(Describe(*Error));
		return;
	}

	OutFailures.Add({ ECaptureManagerFindingKind::ExtractionFailure, ECaptureManagerInspectedField::TakePath, TEXT("An ingest route rejected the take without reporting a reason. Preserve the raw diagnostic for engineering escalation.") });
}

// Config is read from UCaptureManagerEditorSettings on the game thread by the caller and passed in
// here rather than fetched with GetDefault() on this function's own call path, because this runs on
// a worker thread (see InspectCapturedTake) and GetDefault()'s CDO access is not contracted to be
// thread-safe off the game thread.
//
// OutFailures accumulates one entry per route that was attempted and rejected the take. At most two
// routes ever run - Live Link Face, then stereo or mono, which are mutually exclusive on camera count
// - so reporting every attempt is bounded, and it avoids blaming the wrong route when a caller
// intended stereo but only the trailing mono attempt left a reason behind.
static bool ExtractDirectoryMetadata(const FString& Directory, const FExtractionConfig& Config, FTakeMetadata& OutMetadata, ECaptureManagerIngestRoute& OutRoute, TArray<FRouteFailure>& OutFailures)
{
	const TArray<FCaptureManagerTakeDirectoryInfo> Entries = UCaptureManagerIngestBlueprintLibrary::FindTakeDirectories(Directory, false);
	if (Entries.IsEmpty())
	{
		OutFailures.Add({ ECaptureManagerFindingKind::RouteFailure, ECaptureManagerInspectedField::DirectoryEntries, TEXT("No take directory structure was recognized under the supplied path. Run ScanForTakes to list valid takes, or supply the directory that directly contains the take media.") });
		return false;
	}

	if (Entries.Num() > 1)
	{
		OutFailures.Add({ ECaptureManagerFindingKind::RouteFailure, ECaptureManagerInspectedField::DirectoryEntries, TEXT("The supplied path contains multiple take directories and cannot be resolved to one take. Run ScanForTakes and inspect each take directory individually.") });
		return false;
	}

	const FCaptureManagerTakeDirectoryInfo& Entry = Entries[0];

	if (Entry.bIsLiveLinkFace)
	{
		TValueOrError<FTakeMetadata, ELiveLinkFaceExtractionError> Result = UE::CaptureManager::ExtractLiveLinkFaceMetadata(Entry.Path, Config);
		if (Result.IsValid())
		{
			OutMetadata = Result.StealValue();
			OutRoute = ECaptureManagerIngestRoute::LiveLinkFace;
			return true;
		}
		RecordRouteFailure(Result, &DescribeLiveLinkFaceError, OutFailures);
	}

	if (Entry.VideoFiles.Num() == 2 || Entry.ImageSeqDirs.Num() == 2)
	{
		UE::CaptureManager::FStereoVideoDescriptor Descriptor;
		Descriptor.VideoPathA = Entry.VideoFiles.Num() == 2 ? Entry.VideoFiles[0] : Entry.ImageSeqDirs[0];
		Descriptor.VideoPathB = Entry.VideoFiles.Num() == 2 ? Entry.VideoFiles[1] : Entry.ImageSeqDirs[1];
		Descriptor.AudioFilePaths = Entry.AudioFiles;
		Descriptor.CalibrationFilePath = Entry.CalibrationFiles.Num() > 0 ? Entry.CalibrationFiles[0] : FString();
		TValueOrError<FTakeMetadata, EStereoVideoExtractionError> Result = UE::CaptureManager::ExtractStereoVideoMetadata(MoveTemp(Descriptor), Config);
		if (Result.IsValid())
		{
			OutMetadata = Result.StealValue();
			OutRoute = ECaptureManagerIngestRoute::StereoVideo;
			return true;
		}
		RecordRouteFailure(Result, &DescribeStereoVideoError, OutFailures);
	}

	if (Entry.VideoFiles.Num() == 1 || Entry.ImageSeqDirs.Num() == 1)
	{
		UE::CaptureManager::FMonoVideoDescriptor Descriptor;
		Descriptor.VideoFilePath = Entry.VideoFiles.Num() == 1 ? Entry.VideoFiles[0] : Entry.ImageSeqDirs[0];
		Descriptor.AudioFilePaths = Entry.AudioFiles;
		TValueOrError<FTakeMetadata, EMonoVideoExtractionError> Result = UE::CaptureManager::ExtractMonoVideoMetadata(MoveTemp(Descriptor), Config);
		if (Result.IsValid())
		{
			OutMetadata = Result.StealValue();
			OutRoute = ECaptureManagerIngestRoute::MonoVideo;
			return true;
		}
		RecordRouteFailure(Result, &DescribeMonoVideoError, OutFailures);
	}

	if (OutFailures.IsEmpty())
	{
		OutFailures.Add({ ECaptureManagerFindingKind::RouteFailure, ECaptureManagerInspectedField::CandidateStreams, TEXT("The take directory was recognized but holds no camera media that any ingest route accepts. Confirm the take contains one video file or image sequence, or two for a stereo pair.") });
	}

	return false;
}

/** Fills the inspection from resolved take metadata and applies the shared routing and validity checks. */
static void PopulateInspectionFromMetadata(
	const FTakeMetadata& Metadata,
	ECaptureManagerIngestRoute ExtractedRoute,
	FCaptureManagerCapturedTakeInspection& OutInspection)
{
	OutInspection.Slate = Metadata.Slate;
	OutInspection.TakeNumber = Metadata.TakeNumber;
	if (Metadata.DateTime.IsSet())
	{
		OutInspection.CapturedAt = Metadata.DateTime.GetValue();
	}

	bool bStreamsTruncated = false;
	for (const FTakeMetadata::FVideo& Video : Metadata.Video)
	{
		PopulateVideoStream(OutInspection, Video, bStreamsTruncated);
	}
	for (const FTakeMetadata::FAudio& Audio : Metadata.Audio)
	{
		PopulateAudioStream(OutInspection, Audio, bStreamsTruncated);
	}
	for (const FTakeMetadata::FVideo& Depth : Metadata.Depth)
	{
		const int32 PreviousStreamCount = OutInspection.Streams.Num();
		PopulateVideoStream(OutInspection, Depth, bStreamsTruncated);
		if (OutInspection.Streams.Num() > PreviousStreamCount)
		{
			OutInspection.Streams.Last().MediaCategory = ECaptureManagerMediaCategory::Depth;
		}
	}
	for (const FTakeMetadata::FCalibration& Calibration : Metadata.Calibration)
	{
		if (OutInspection.Calibrations.Num() >= MaxCalibrations)
		{
			AddTruncationFinding(OutInspection, ECaptureManagerInspectedField::Calibration, TEXT("Calibration list reached its cap; additional calibrations were omitted."), ECaptureManagerFindingSeverity::Warning);
			break;
		}
		FCaptureManagerCalibrationMetadata& Entry = OutInspection.Calibrations.AddDefaulted_GetRef();
		Entry.Path = Calibration.Path;
		Entry.Name = Calibration.Name;
		Entry.Format = Calibration.Format;
	}
	OutInspection.bStereoPair = Metadata.Video.Num() == 2;
	if (ExtractedRoute != ECaptureManagerIngestRoute::Undetermined)
	{
		OutInspection.SuggestedRoute = ExtractedRoute;
	}
	else if (Metadata.Video.Num() == 2)
	{
		OutInspection.SuggestedRoute = ECaptureManagerIngestRoute::StereoVideo;
	}
	else if (Metadata.Video.Num() == 1)
	{
		OutInspection.SuggestedRoute = ECaptureManagerIngestRoute::MonoVideo;
	}
	else
	{
		OutInspection.SuggestedRoute = ECaptureManagerIngestRoute::Undetermined;
	}
	CheckCrossCameraConsistency(OutInspection);
	// Stream truncation is routing-critical: a partial stream list cannot guarantee a complete ingest.
	OutInspection.bIngestable = !bStreamsTruncated && OutInspection.Streams.Num() > 0 && OutInspection.SuggestedRoute != ECaptureManagerIngestRoute::Undetermined;
	for (const FCaptureManagerInspectionStream& Stream : OutInspection.Streams)
	{
		if (Stream.MediaCategory != ECaptureManagerMediaCategory::Audio && !IsValidFrameRate(Stream.FrameRate))
		{
			OutInspection.bIngestable = false;
		}
		if (!IsIngestableMediaCategory(Stream.MediaCategory))
		{
			OutInspection.bIngestable = false;
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Error, ECaptureManagerFindingKind::Unsupported, ECaptureManagerInspectedField::MediaFormat, Stream.CameraName, TEXT("Stream media category is not one any ingest route accepts."));
		}
	}
}

/** Inspects only the supplied video file as standalone mono footage. */
static ECaptureManagerInspectionError InspectVideoFile(
	const FString& VideoPath,
	const FExtractionConfig& Config,
	FCaptureManagerCapturedTakeInspection& OutInspection,
	FString& OutErrorMessage)
{
	FMonoVideoDescriptor Descriptor;
	Descriptor.VideoFilePath = VideoPath;
	TValueOrError<FTakeMetadata, EMonoVideoExtractionError> Result = ExtractMonoVideoMetadata(MoveTemp(Descriptor), Config);
	if (!Result.IsValid())
	{
		TArray<FRouteFailure> Failures;
		RecordRouteFailure(Result, &DescribeMonoVideoError, Failures);
		OutErrorMessage = FString::Printf(TEXT("NoRecognizedMedia: the video file could not be inspected. %s"), *Failures[0].Message);
		return ECaptureManagerInspectionError::NoRecognizedMedia;
	}

	PopulateInspectionFromMetadata(Result.GetValue(), ECaptureManagerIngestRoute::MonoVideo, OutInspection);
	return ECaptureManagerInspectionError::None;
}

static ECaptureManagerInspectionError InspectPath(
	const FString& TakePath,
	const FExtractionConfig& Config,
	FCaptureManagerCapturedTakeInspection& OutInspection,
	FString& OutErrorMessage)
{
	const FString FullPath = FPaths::ConvertRelativePathToFull(TakePath);
	OutInspection.ResolvedPath = FullPath;

	if (!FPaths::FileExists(FullPath) && !FPaths::DirectoryExists(FullPath))
	{
		OutErrorMessage = TEXT("PathNotFound: provide an existing absolute path to a video file (.mp4, .mov, .avi, .mkv, .webm), .cptake archive, take directory, or take metadata JSON file.");
		return ECaptureManagerInspectionError::PathNotFound;
	}

	// Video files are routed before metadata resolution so their bytes never reach ParseTake.
	if (FPaths::FileExists(FullPath) && IsVideoExtension(FPaths::GetExtension(FullPath)))
	{
		return InspectVideoFile(FullPath, Config, OutInspection, OutErrorMessage);
	}

	if (FPaths::FileExists(FullPath) && !FPaths::GetExtension(FullPath).Equals(TEXT("cptake"), ESearchCase::IgnoreCase) && !FPaths::GetExtension(FullPath).Equals(TEXT("json"), ESearchCase::IgnoreCase))
	{
		OutErrorMessage = TEXT("NotFileOrDirectory: provide a video file (.mp4, .mov, .avi, .mkv, .webm), .cptake archive, take directory, or take metadata JSON file.");
		return ECaptureManagerInspectionError::NotFileOrDirectory;
	}

	FString MetadataFile;
	if (FPaths::GetExtension(FullPath).Equals(TEXT("cptake"), ESearchCase::IgnoreCase) || FPaths::DirectoryExists(FullPath))
	{
		if (FPaths::DirectoryExists(FullPath))
		{
			TArray<FString> Archives;
			IFileManager::Get().FindFiles(Archives, *(FullPath / TEXT("*.cptake")), true, false);
			if (Archives.Num() > 1)
			{
				OutErrorMessage = TEXT("AmbiguousArchive: select one .cptake archive explicitly; the directory contains multiple archives.");
				return ECaptureManagerInspectionError::AmbiguousArchive;
			}
			if (Archives.Num() == 1)
			{
				OutInspection.bIsArchive = true;
				const FString ArchivePath = FullPath / Archives[0];
				OutInspection.ResolvedPath = ArchivePath;
				FindMetadataFile(ArchivePath, MetadataFile);
			}
			else
			{
				FindMetadataFile(FullPath, MetadataFile);
			}
		}
		else
		{
			OutInspection.bIsArchive = true;
			OutInspection.ResolvedPath = FullPath;
			FindMetadataFile(FullPath, MetadataFile);
		}
	}
	else
	{
		MetadataFile = FullPath;
	}

	FTakeMetadata Metadata;
	ECaptureManagerIngestRoute ExtractedRoute = ECaptureManagerIngestRoute::Undetermined;
	TArray<FRouteFailure> RouteFailures;
	FText MetadataParseErrorMessage;
	bool bExtractedArchive = false;
	if (OutInspection.bIsArchive && !MetadataFile.IsEmpty())
	{
		TValueOrError<FTakeMetadata, ETakeArchiveExtractionError> Result = UE::CaptureManager::ExtractTakeArchiveMetadata(MetadataFile, Config);
		if (Result.IsValid())
		{
			Metadata = Result.StealValue();
			bExtractedArchive = true;
			ExtractedRoute = ECaptureManagerIngestRoute::TakeArchive;
		}
		else
		{
			RecordRouteFailure(Result, &DescribeTakeArchiveError, RouteFailures);
		}
	}
	const bool bExtractedDirectory = !bExtractedArchive && FPaths::DirectoryExists(FullPath) && ExtractDirectoryMetadata(FullPath, Config, Metadata, ExtractedRoute, RouteFailures);
	const bool bParsedMetadata = !bExtractedArchive && !bExtractedDirectory && !MetadataFile.IsEmpty() && ParseTake(MetadataFile, Metadata, MetadataParseErrorMessage);
	if (bExtractedArchive || bExtractedDirectory || bParsedMetadata)
	{
		PopulateInspectionFromMetadata(Metadata, ExtractedRoute, OutInspection);
		return ECaptureManagerInspectionError::None;
	}

	const bool bMetadataParseFailed = !bExtractedArchive && !bExtractedDirectory && !MetadataFile.IsEmpty() && !bParsedMetadata;
	const ECaptureManagerInspectionError Error = OutInspection.bIsArchive || bMetadataParseFailed
		? ECaptureManagerInspectionError::ArchiveUnreadable
		: ECaptureManagerInspectionError::NoRecognizedMedia;
	OutErrorMessage = Error == ECaptureManagerInspectionError::ArchiveUnreadable
		? (MetadataParseErrorMessage.IsEmpty()
			? TEXT("ArchiveUnreadable: the take metadata could not be parsed.")
			: FString::Printf(TEXT("ArchiveUnreadable: the take metadata could not be parsed: %s"), *MetadataParseErrorMessage.ToString()))
		: TEXT("NoRecognizedMedia: no ingest route recognized the supplied take.");
	for (const FRouteFailure& Failure : RouteFailures)
	{
		OutErrorMessage += FString::Printf(TEXT(" %s"), *Failure.Message);
	}
	return Error;
}

static FCaptureManagerCapturedTakeInspection InspectOnWorker(
	const FString& TakePath,
	const FExtractionConfig& Config,
	ECaptureManagerInspectionError& OutError,
	FString& OutErrorMessage)
{
	FCaptureManagerCapturedTakeInspection Inspection;
	OutError = InspectPath(TakePath, Config, Inspection, OutErrorMessage);
	return Inspection;
}

/** Snapshots the extraction-relevant editor settings. Must be called on the game thread. */
static FExtractionConfig MakeExtractionConfigFromSettings()
{
	check(IsInGameThread());

	FExtractionConfig Config;
	if (const UCaptureManagerEditorSettings* Settings = GetDefault<UCaptureManagerEditorSettings>())
	{
		Config.bUseFFprobe = Settings->bEnableThirdPartyEncoder;
		Config.FFmpegPath = Settings->ThirdPartyEncoder.FilePath;
	}

	return Config;
}

static FString ReadSequenceCameraId(const UImgMediaSource* Sequence)
{
#if WITH_METADATA
	if (Sequence != nullptr)
	{
		if (UPackage* Package = Sequence->GetPackage())
		{
			FMetaData& MetaData = Package->GetMetaData();
			if (MetaData.HasValue(Sequence, TEXT("CameraId")))
			{
				return MetaData.GetValue(Sequence, TEXT("CameraId"));
			}
		}
	}
#endif

	return FString();
}

/**
 * Returns one label per sequence: the CameraId metadata ingest writes on the sequence asset, otherwise
 * "<FallbackPrefix> <index>" for null sequences or sequences without that metadata. Must be called on the game thread.
 */
static TArray<FString> BuildSequenceCameraNames(const TArray<TObjectPtr<UImgMediaSource>>& Sequences, const TCHAR* FallbackPrefix)
{
	check(IsInGameThread());

	TArray<FString> CameraNames;
	CameraNames.Reserve(Sequences.Num());
	for (int32 Index = 0; Index < Sequences.Num(); ++Index)
	{
		FString CameraId = ReadSequenceCameraId(Sequences[Index]);
		if (CameraId.IsEmpty())
		{
			CameraId = FString::Printf(TEXT("%s %d"), FallbackPrefix, Index);
		}

		CameraNames.Add(MoveTemp(CameraId));
	}

	return CameraNames;
}

static TArray<FString> BuildImageSequenceCameraNames(const UFootageCaptureData& CaptureData)
{
	return BuildSequenceCameraNames(CaptureData.ImageSequences, TEXT("Camera"));
}

static TArray<FString> BuildDepthSequenceCameraNames(const UFootageCaptureData& CaptureData)
{
	return BuildSequenceCameraNames(CaptureData.DepthSequences, TEXT("Depth"));
}
}

UCaptureManagerInspectionAsyncResult* UCaptureManagerInspectionTools::InspectCapturedTake(const FString& TakePath)
{
	UCaptureManagerInspectionAsyncResult* Result = NewObject<UCaptureManagerInspectionAsyncResult>();
	TStrongObjectPtr<UCaptureManagerInspectionAsyncResult> LifetimeGuard(Result);

	// Snapshot the editor settings here, on the game thread, and hand the plain-data config to the
	// worker: the extraction code must not touch the settings CDO off the game thread.
	const UE::CaptureManager::FExtractionConfig Config = UE::CaptureManager::Private::MakeExtractionConfigFromSettings();

	using FResult = TValueOrError<FCaptureManagerCapturedTakeInspection, FString>;

	UE::Tasks::TTask<FResult> Executor =
		UE::Tasks::Launch(UE_SOURCE_LOCATION, [TakePath, Config, LifetimeGuard = LifetimeGuard]() -> FResult
	{
		ECaptureManagerInspectionError ErrorCode = ECaptureManagerInspectionError::None;
		FString ErrorMessage;
		FCaptureManagerCapturedTakeInspection Inspection = UE::CaptureManager::Private::InspectOnWorker(TakePath, Config, ErrorCode, ErrorMessage);

		if (ErrorCode != ECaptureManagerInspectionError::None)
		{
			return MakeError(MoveTemp(ErrorMessage));
		}
		
		return MakeValue(MoveTemp(Inspection));
	}, UE::Tasks::ETaskPriority::BackgroundNormal);

	UE::Tasks::FTask ResultHandler = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Executor, LifetimeGuard = LifetimeGuard]() mutable
	{
		check(IsInGameThread());

		FResult ExecutionResult = MoveTemp(Executor.GetResult());

		if (ExecutionResult.HasError())
		{
			LifetimeGuard->SetError(ExecutionResult.StealError());
		}
		else
		{
			LifetimeGuard->SetValue(ExecutionResult.StealValue());
		}

	}, Executor, UE::Tasks::ETaskPriority::Normal, UE::Tasks::EExtendedTaskPriority::GameThreadNormalPri);

	return Result;
}

FCaptureManagerFootageCaptureInspection UCaptureManagerInspectionTools::InspectFootageCapture(UFootageCaptureData* CaptureData)
{
	using namespace UE::CaptureManager::Private;

	FCaptureManagerFootageCaptureInspection OutInspection;
	if (CaptureData == nullptr)
	{
		OutInspection.Error = ECaptureManagerInspectionError::InvalidCaptureData;
		AddFinding(OutInspection, 
				   ECaptureManagerFindingSeverity::Error,
				   ECaptureManagerFindingKind::InvalidValue,
				   ECaptureManagerInspectedField::CaptureData,
				   FString(),
				   TEXT("Provide a valid ingested UFootageCaptureData asset."));
		return OutInspection;
	}

	OutInspection.AssetPath = CaptureData->GetPathName();
	OutInspection.Calibrations = CaptureData->CameraCalibrations;
	const int32 CalibrationCountBeforeCap = OutInspection.Calibrations.Num();
	if (CalibrationCountBeforeCap > MaxCalibrations)
	{
		OutInspection.Calibrations.SetNum(MaxCalibrations);
		AddTruncationFinding(OutInspection, ECaptureManagerInspectedField::Calibration, TEXT("Calibration list reached its cap; additional calibrations were omitted."), ECaptureManagerFindingSeverity::Warning);
	}

	const TArray<FString> ImageSequenceCameraNames = BuildImageSequenceCameraNames(*CaptureData);
	const TArray<FString> DepthSequenceCameraNames = BuildDepthSequenceCameraNames(*CaptureData);

	TMap<const UImgMediaSource*, int32> FirstImageSequenceIndices;
	for (int32 Index = 0; Index < CaptureData->ImageSequences.Num(); ++Index)
	{
		const TObjectPtr<UImgMediaSource>& Sequence = CaptureData->ImageSequences[Index];
		if (Sequence == nullptr)
		{
			continue;
		}

		if (const int32* FirstIndex = FirstImageSequenceIndices.Find(Sequence.Get()))
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::InvalidValue, ECaptureManagerInspectedField::CandidateStreams, ImageSequenceCameraNames[Index], FString::Printf(TEXT("ImageSequences[%d] duplicates ImageSequences[%d] ('%s')."), Index, *FirstIndex, *Sequence->GetPathName()));
		}
		else
		{
			FirstImageSequenceIndices.Add(Sequence.Get(), Index);
		}
	}

	TMap<const UImgMediaSource*, int32> FirstDepthSequenceIndices;
	for (int32 Index = 0; Index < CaptureData->DepthSequences.Num(); ++Index)
	{
		const TObjectPtr<UImgMediaSource>& Sequence = CaptureData->DepthSequences[Index];
		if (Sequence == nullptr)
		{
			continue;
		}

		if (const int32* ImageIndex = FirstImageSequenceIndices.Find(Sequence.Get()))
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Error, ECaptureManagerFindingKind::InvalidValue, ECaptureManagerInspectedField::CandidateStreams, DepthSequenceCameraNames[Index], FString::Printf(TEXT("DepthSequences[%d] references the same asset as ImageSequences[%d] ('%s')."), Index, *ImageIndex, *Sequence->GetPathName()));
		}

		if (const int32* FirstDepthIndex = FirstDepthSequenceIndices.Find(Sequence.Get()))
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::InvalidValue, ECaptureManagerInspectedField::CandidateStreams, DepthSequenceCameraNames[Index], FString::Printf(TEXT("DepthSequences[%d] duplicates DepthSequences[%d] ('%s')."), Index, *FirstDepthIndex, *Sequence->GetPathName()));
		}
		else
		{
			FirstDepthSequenceIndices.Add(Sequence.Get(), Index);
		}
	}

	TMap<const USoundWave*, int32> FirstAudioTrackIndices;
	for (int32 Index = 0; Index < CaptureData->AudioTracks.Num(); ++Index)
	{
		USoundWave* AudioTrack = CaptureData->AudioTracks[Index];
		if (AudioTrack == nullptr)
		{
			continue;
		}

		if (const int32* FirstIndex = FirstAudioTrackIndices.Find(AudioTrack))
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::InvalidValue, ECaptureManagerInspectedField::CandidateStreams, FString::Printf(TEXT("Audio %d"), Index), FString::Printf(TEXT("AudioTracks[%d] duplicates AudioTracks[%d] ('%s')."), Index, *FirstIndex, *AudioTrack->GetPathName()));
		}
		else
		{
			FirstAudioTrackIndices.Add(AudioTrack, Index);
		}
	}

	int32 SkippedCandidates = 0;
	for (int32 Index = 0; Index < CaptureData->ImageSequences.Num(); ++Index)
	{
		if (OutInspection.Streams.Num() >= MaxStreams)
		{
			break;
		}
		const TObjectPtr<UImgMediaSource>& Sequence = CaptureData->ImageSequences[Index];
		if (Sequence == nullptr)
		{
			++SkippedCandidates;
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Error, ECaptureManagerFindingKind::InvalidValue, ECaptureManagerInspectedField::CandidateStreams, ImageSequenceCameraNames[Index], TEXT("Image sequence entry is null."));
			continue;
		}
		FCaptureManagerInspectionStream& Stream = OutInspection.Streams.AddDefaulted_GetRef();
		Stream.CameraName = ImageSequenceCameraNames[Index];
		Stream.MediaCategory = ECaptureManagerMediaCategory::ImageSequence;
		Stream.FilePath = Sequence->GetFullPath();
		Stream.StartTimecode = Sequence->StartTimecode;
		Stream.FrameRate = Sequence->FrameRateOverride;

		FImageSequenceInfo Info;
		const bool bReadSequenceInfo = FImageSequenceUtils::GetImageSequenceInfoFromAsset(Sequence, Info);
		if (!bReadSequenceInfo)
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::ExtractionFailure, ECaptureManagerInspectedField::CandidateStreams, Stream.CameraName, TEXT("Image sequence metadata could not be read from the referenced asset."));
		}

		if (!IsValidFrameRate(Stream.FrameRate))
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Error, ECaptureManagerFindingKind::InvalidValue, ECaptureManagerInspectedField::FrameRate, Stream.CameraName, TEXT("Image sequence frame rate is invalid."));
		}
		else if (LooksLikeTimebase(Stream.FrameRate) || !IsPlausibleFrameRate(Stream.FrameRate))
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::ImplausibleValue, ECaptureManagerInspectedField::FrameRate, Stream.CameraName, TEXT("Image sequence frame rate is implausible for captured media."));
		}

		if (Stream.StartTimecode == FTimecode())
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::ImplausibleValue, ECaptureManagerInspectedField::StartTimecode, Stream.CameraName, TEXT("Image sequence timecode is implausible for captured media."));
		}

		if (bReadSequenceInfo)
		{
			Stream.FrameWidth = Info.Dimensions.X;
			Stream.FrameHeight = Info.Dimensions.Y;
			Stream.FrameCount = Info.NumImages;
			Stream.Format = Info.Format;
		}
	}

	for (int32 Index = 0; Index < CaptureData->DepthSequences.Num() && OutInspection.Streams.Num() < MaxStreams; ++Index)
	{
		const TObjectPtr<UImgMediaSource>& Sequence = CaptureData->DepthSequences[Index];
		if (Sequence == nullptr)
		{
			++SkippedCandidates;
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Error, ECaptureManagerFindingKind::InvalidValue, ECaptureManagerInspectedField::CandidateStreams, DepthSequenceCameraNames[Index], TEXT("Depth sequence entry is null."));
			continue;
		}
		FCaptureManagerInspectionStream& Stream = OutInspection.Streams.AddDefaulted_GetRef();
		Stream.CameraName = DepthSequenceCameraNames[Index];
		Stream.MediaCategory = ECaptureManagerMediaCategory::Depth;
		Stream.FilePath = Sequence->GetFullPath();
		Stream.StartTimecode = Sequence->StartTimecode;
		Stream.FrameRate = Sequence->FrameRateOverride;

		FImageSequenceInfo Info;
		const bool bReadSequenceInfo = FImageSequenceUtils::GetImageSequenceInfoFromAsset(Sequence, Info);
		if (!bReadSequenceInfo)
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::ExtractionFailure, ECaptureManagerInspectedField::CandidateStreams, Stream.CameraName, TEXT("Depth sequence metadata could not be read from the referenced asset."));
		}

		if (!IsValidFrameRate(Stream.FrameRate))
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Error, ECaptureManagerFindingKind::InvalidValue, ECaptureManagerInspectedField::FrameRate, Stream.CameraName, TEXT("Depth sequence frame rate is invalid."));
		}
		else if (LooksLikeTimebase(Stream.FrameRate) || !IsPlausibleFrameRate(Stream.FrameRate))
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::ImplausibleValue, ECaptureManagerInspectedField::FrameRate, Stream.CameraName, TEXT("Depth sequence frame rate is implausible for captured media."));
		}

		if (Stream.StartTimecode == FTimecode())
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::ImplausibleValue, ECaptureManagerInspectedField::StartTimecode, Stream.CameraName, TEXT("Depth sequence timecode is implausible for captured media."));
		}

		if (bReadSequenceInfo)
		{
			Stream.FrameWidth = Info.Dimensions.X;
			Stream.FrameHeight = Info.Dimensions.Y;
			Stream.FrameCount = Info.NumImages;
			Stream.Format = Info.Format;
		}
	}

	for (int32 Index = 0; Index < CaptureData->AudioTracks.Num() && OutInspection.Streams.Num() < MaxStreams; ++Index)
	{
		USoundWave* AudioTrack = CaptureData->AudioTracks[Index];
		if (AudioTrack == nullptr)
		{
			++SkippedCandidates;
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Error, ECaptureManagerFindingKind::InvalidValue, ECaptureManagerInspectedField::CandidateStreams, FString::Printf(TEXT("Audio %d"), Index), TEXT("Audio track entry is null."));
			continue;
		}

		FCaptureManagerInspectionStream& Stream = OutInspection.Streams.AddDefaulted_GetRef();
		Stream.CameraName = FString::Printf(TEXT("Audio %d"), Index);
		Stream.MediaCategory = ECaptureManagerMediaCategory::Audio;
		Stream.FilePath = AudioTrack->GetPathName();
		// Capture Manager audio assets are guaranteed to originate from the WAV-only pipeline.
		Stream.Format = TEXT("wav");
		Stream.StartTimecode = USoundWaveTimecodeUtils::GetTimecode(AudioTrack);
		Stream.FrameRate = USoundWaveTimecodeUtils::GetFrameRate(AudioTrack);

		if (!IsValidFrameRate(Stream.FrameRate))
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Error, ECaptureManagerFindingKind::InvalidValue, ECaptureManagerInspectedField::FrameRate, Stream.CameraName, TEXT("Audio track frame rate is invalid."));
		}
		else if (LooksLikeTimebase(Stream.FrameRate) || !IsPlausibleFrameRate(Stream.FrameRate))
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::ImplausibleValue, ECaptureManagerInspectedField::FrameRate, Stream.CameraName, TEXT("Audio track frame rate is implausible for captured media."));
		}

		if (Stream.StartTimecode == FTimecode())
		{
			AddFinding(OutInspection, ECaptureManagerFindingSeverity::Warning, ECaptureManagerFindingKind::ImplausibleValue, ECaptureManagerInspectedField::StartTimecode, Stream.CameraName, TEXT("Audio track timecode is implausible for captured media."));
		}
	}

	CheckCrossCameraConsistency(OutInspection);

	const int32 TotalStreamCandidates = CaptureData->ImageSequences.Num() + CaptureData->DepthSequences.Num() + CaptureData->AudioTracks.Num() - SkippedCandidates;
	if (TotalStreamCandidates > OutInspection.Streams.Num())
	{
		AddTruncationFinding(OutInspection, ECaptureManagerInspectedField::CandidateStreams, TEXT("Stream list reached its cap; additional streams were omitted."), ECaptureManagerFindingSeverity::Warning);
	}

	return OutInspection;
}

UCaptureManagerFrameReadAsyncResult* UCaptureManagerInspectionTools::ReadFootageCaptureFrame(
	UFootageCaptureData* CaptureData,
	int32 CameraIndex,
	int32 FrameIndex,
	int32 MaxEdgePixels)
{
	using namespace UE::AsyncFunctionResult;

	if (CaptureData == nullptr)
	{
		return MakeErrorResult<UCaptureManagerFrameReadAsyncResult>(TEXT("InvalidCaptureData: A valid UFootageCaptureData asset is required."));
	}

	if (!CaptureData->ImageSequences.IsValidIndex(CameraIndex))
	{
		return MakeErrorResult<UCaptureManagerFrameReadAsyncResult>(FString::Printf(TEXT("CameraIndexOutOfRange: CameraIndex %d is invalid. Asset has %d camera image sequence(s)."),
			CameraIndex, CaptureData->ImageSequences.Num()));
	}

	const TObjectPtr<UImgMediaSource>& Sequence = CaptureData->ImageSequences[CameraIndex];
	if (Sequence == nullptr)
	{
		return MakeErrorResult<UCaptureManagerFrameReadAsyncResult>(FString::Printf(TEXT("InvalidImageSequence: Image sequence at camera index %d is null."), CameraIndex));
	}

	const FString SequencePath = Sequence->GetFullPath();

	// A fresh module load is only allowed on the game thread; the worker then gets the already-loaded module.
	FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));

	const int32 ClampedMaxEdge = FMath::Clamp(MaxEdgePixels, 128, 2048);
	const FString CameraName = UE::CaptureManager::Private::BuildImageSequenceCameraNames(*CaptureData)[CameraIndex];

	UCaptureManagerFrameReadAsyncResult* Result = NewObject<UCaptureManagerFrameReadAsyncResult>();
	TStrongObjectPtr<UCaptureManagerFrameReadAsyncResult> LifetimeGuard(Result);

	using FResult = TValueOrError<FCaptureManagerFrameReadValue, FString>;
	UE::Tasks::TTask<FResult> Executor = 
		UE::Tasks::Launch(UE_SOURCE_LOCATION, [SequencePath, CameraIndex, CameraName, FrameIndex, ClampedMaxEdge, LifetimeGuard = LifetimeGuard]() -> FResult
	{
		if (SequencePath.IsEmpty() || !IFileManager::Get().DirectoryExists(*SequencePath))
		{
			return MakeError(FString::Printf(TEXT("SequenceDirectoryNotFound: Directory '%s' does not exist."), *SequencePath));
		}

		TArray<FString> ImageFiles;
		if (!FImageSequenceUtils::GetImageSequenceFilesFromPath(SequencePath, ImageFiles, true) || ImageFiles.IsEmpty())
		{
			return MakeError(FString::Printf(TEXT("NoImagesFound: No image files found in sequence directory '%s'."), *SequencePath));
		}

		if (!ImageFiles.IsValidIndex(FrameIndex))
		{
			return MakeError(FString::Printf(TEXT("FrameIndexOutOfRange: Requested frame index %d is out of range [0, %d)."),
				FrameIndex, ImageFiles.Num()));
		}

		const FString SelectedFileName = ImageFiles[FrameIndex];
		const FString FullFilePath = FPaths::Combine(SequencePath, SelectedFileName);

		TArray64<uint8> FileBytes;
		if (!FFileHelper::LoadFileToArray(FileBytes, *FullFilePath))
		{
			return MakeError(FString::Printf(TEXT("FileReadFailed: Failed to read file '%s'."), *FullFilePath));
		}

		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		if (ImageWrapperModule.DetectImageFormat(FileBytes.GetData(), FileBytes.Num()) == EImageFormat::EXR)
		{
			return MakeError(FString::Printf(TEXT("UnsupportedImageFormat: Unsupported image format detected '%s'."), *FullFilePath));
		}

		FImage DecodedImage;
		if (!ImageWrapperModule.DecompressImage(FileBytes.GetData(), FileBytes.Num(), DecodedImage))
		{
			return MakeError(FString::Printf(TEXT("ImageDecodeFailed: Failed to decode image '%s'."), *FullFilePath));
		}

		const int32 LongestEdge = FMath::Max(DecodedImage.SizeX, DecodedImage.SizeY);
		if (LongestEdge > ClampedMaxEdge)
		{
			const double Scale = static_cast<double>(ClampedMaxEdge) / static_cast<double>(LongestEdge);
			const int32 NewX = FMath::Max(1, FMath::RoundToInt32(DecodedImage.SizeX * Scale));
			const int32 NewY = FMath::Max(1, FMath::RoundToInt32(DecodedImage.SizeY * Scale));

			FImage ResizedImage;
			FImageCore::ResizeImageAllocDest(DecodedImage, ResizedImage, NewX, NewY);
			DecodedImage = MoveTemp(ResizedImage);
		}

		FToolsetImage ToolsetImage;
		if (!ToolsetImage.SetFromImageView(DecodedImage, true))
		{
			return MakeError(FString::Printf(TEXT("ImageEncodeFailed: Failed to encode image '%s' into ToolsetImage format."), *FullFilePath));
		}

		ToolsetImage.Label = FString::Printf(TEXT("%s - Frame %d"), *CameraName, FrameIndex);

		FCaptureManagerFrameReadValue ResultValue;
		ResultValue.CameraIndex = CameraIndex;
		ResultValue.CameraName = CameraName;
		ResultValue.FrameIndex = FrameIndex;
		ResultValue.SourceFileName = SelectedFileName;
		ResultValue.Width = DecodedImage.SizeX;
		ResultValue.Height = DecodedImage.SizeY;
		ResultValue.Image = MoveTemp(ToolsetImage);

		return MakeValue(MoveTemp(ResultValue));

	}, UE::Tasks::ETaskPriority::BackgroundNormal);

	UE::Tasks::FTask ResultHandler = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Executor, LifetimeGuard = LifetimeGuard]() mutable
	{
		check(IsInGameThread());

		FResult ExecutionResult = MoveTemp(Executor.GetResult());

		if (ExecutionResult.HasError())
		{
			LifetimeGuard->SetError(ExecutionResult.StealError());
		}
		else
		{
			LifetimeGuard->SetValue(ExecutionResult.StealValue());
		}

	}, Executor, UE::Tasks::ETaskPriority::Normal, UE::Tasks::EExtendedTaskPriority::GameThreadNormalPri);

	return Result;
}
