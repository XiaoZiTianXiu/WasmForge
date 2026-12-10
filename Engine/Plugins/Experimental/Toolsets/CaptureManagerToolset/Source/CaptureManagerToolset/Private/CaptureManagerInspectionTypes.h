// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/FrameRate.h"
#include "Misc/Timecode.h"
#include "Misc/Timespan.h"

#include "CaptureManagerInspectionTypes.generated.h"

class UCameraCalibration;

/** Severity of an inspection finding. */
UENUM(BlueprintType)
enum class ECaptureManagerFindingSeverity : uint8
{
	/** Informational result that does not indicate a repair is needed. Example: image-sequence media has no embedded timecode. */
	Info,

	/** A field is suspicious, incomplete, or evidence was truncated, but inspection completed. Review the finding before ingest. */
	Warning,

	/** A routing-critical problem prevents safe ingestion or makes the inspection result incomplete. Read the associated finding and call-level Error to determine the next action. */
	Error
};

/** Category of media a stream row describes. */
UENUM(BlueprintType)
enum class ECaptureManagerMediaCategory : uint8
{
	/** The stream kind could not be determined from the selected route or asset graph. */
	Unknown,

	/** A time-based video file stream. */
	Video,

	/** A numbered image-sequence directory. Embedded media timecode is normally absent. */
	ImageSequence,

	/** An audio stream associated with the take or footage asset. */
	Audio,

	/** A depth stream associated with the take or footage asset. */
	Depth,

	/** A calibration file or post-ingest calibration asset reference. */
	Calibration
};

/** Ingest route suggested by inspection, matching the available ingest verbs. */
UENUM(BlueprintType)
enum class ECaptureManagerIngestRoute : uint8
{
	/** No safe ingest route was selected because media recognition or routing evidence is incomplete. */
	Undetermined,

	/** One video or image-sequence camera is routed through the mono-video ingest path. */
	MonoVideo,

	/** Two paired video or image-sequence cameras are routed through the stereo-video ingest path. */
	StereoVideo,

	/** A recognized .cptake archive is routed through archive extraction. */
	TakeArchive,

	/** A Live Link Face capture directory is routed through its directory metadata extractor. */
	LiveLinkFace
};

/** Call-level fault. A non-None value means the inspection payload is not usable. */
UENUM(BlueprintType)
enum class ECaptureManagerInspectionError : uint8
{
	/** The call completed and returned an inspection payload. Field-level issues may still appear as findings. */
	None,

	/** The supplied take path does not exist. Correct the path or run ScanForTakes; retrying the same path cannot succeed. */
	PathNotFound,

	/** The supplied file type is not accepted. Provide a video file (.mp4, .mov, .avi, .mkv, .webm), .cptake file, take metadata JSON file, or take directory. */
	NotFileOrDirectory,

	/** The directory contains several .cptake archives and cannot be resolved deterministically. Select one archive explicitly. */
	AmbiguousArchive,

	/** The resolved path contains no media recognized by the discovery routes. Run ScanForTakes or provide the correct take. */
	NoRecognizedMedia,

	/** The archive or resolved take metadata cannot be read. Repair or re-export the source; do not infer field values from defaults. */
	ArchiveUnreadable,

	/** Access to the path was denied. Fix permissions or supply an accessible path. */
	PermissionDenied,

	/** The post-ingest object is null, invalid, or not a usable UFootageCaptureData. Supply a valid ingested asset. */
	InvalidCaptureData,

	/** An unexpected tool-boundary failure occurred. Preserve the raw diagnostic for engineering escalation. */
	Internal
};

/** Reflected identity of the field a finding refers to. Branch on this rather than parsing Message text. */
UENUM(BlueprintType)
enum class ECaptureManagerInspectedField : uint8
{
	/** No single inspected field applies; use for a call-level or aggregate finding. */
	None,

	/** The supplied or resolved take path. */
	TakePath,

	/** Declared or independently observed media format. */
	MediaFormat,

	/** Declared or observed frame-rate field and its comparisons. */
	FrameRate,

	/** Declared or observed start timecode. */
	StartTimecode,

	/** Observed end timecode or derived timing endpoint. */
	EndTimecode,

	/** Declared or observed frame count. */
	FrameCount,

	/** Observed media duration or related timing field. */
	Duration,

	/** Declared or observed width and height. */
	Resolution,

	/** Media orientation. */
	Orientation,

	/** Audio presence or audio metadata. */
	Audio,

	/** Cross-camera pairing and consistency. */
	StereoPairing,

	/** Pre-ingest calibration file metadata or post-ingest calibration asset. */
	Calibration,

	/** Directory enumeration used to resolve a take. */
	DirectoryEntries,

	/** Candidate media streams used for route selection. */
	CandidateStreams,

	/** The post-ingest UFootageCaptureData input. */
	CaptureData
};

/** Machine-readable classification of a finding. Branch on this rather than matching Message text. */
UENUM(BlueprintType)
enum class ECaptureManagerFindingKind : uint8
{
	/** No classified finding kind. */
	None,

	/** Mandatory frame rate or start timecode is absent or unavailable. */
	MissingMandatoryMetadata,

	/** An image sequence has no embedded timecode. This is expected for the format and does not stop inspection. */
	ImageSequenceTimecodeAbsent,

	/** Declared and observed rates differ exactly as rational values. No float epsilon is used. */
	RateMismatch,

	/** The mismatch is the exact 1.001-family relationship, such as 30 versus 30000/1001. It must not be hidden by a 0.1% tolerance. */
	NtscFamilyMismatch,

	/** Timecode components differ, including Subframe or drop-frame format. */
	TimecodeMismatch,

	/** Paired streams disagree in a value expected to be shared. */
	CrossCameraInconsistency,

	/** A raw value is outside the documented plausible range or resembles a timebase. */
	ImplausibleValue,

	/** A value fails native type validity, such as denominator zero or invalid timecode components. */
	InvalidValue,

	/** Related values disagree, such as frame count versus duration times rate. */
	RelationshipMismatch,

	/** Declared format conflicts with the actual extension or an independently observed format. */
	FormatMismatch,

	/** A bounded collection was truncated. The payload is partial; the finding field and message identify the collection. */
	TruncatedEvidence,

	/** Inspection cannot establish a safe ingest route. */
	RouteFailure,

	/** A field-level extractor failed. */
	ExtractionFailure,

	/** The selected reader does not support the media format. */
	Unsupported,

	/** Access was denied. */
	Permission,

	/** A bounded operation timed out and retry may be safe. */
	Timeout
};

/** Media orientation reported by inspection. */
UENUM(BlueprintType)
enum class ECaptureManagerInspectionOrientation : uint8
{
	/** Orientation could not be determined. Do not assume Original. */
	Unknown,

	/** No rotation is applied relative to the stored frame. */
	Original,

	/** The frame is rotated 90 degrees clockwise for display. */
	CW90,

	/** The frame is rotated 180 degrees for display. */
	CW180,

	/** The frame is rotated 270 degrees clockwise for display. */
	CW270
};

/**
 * A compact inspection row for one camera or media stream. Absent metadata is left at its native
 * default; a default value is not evidence that the source declared it. Findings explain every
 * absence that is actionable, so read Findings before treating a default as a real value.
 */
USTRUCT(BlueprintType)
struct FCaptureManagerInspectionStream
{
	GENERATED_BODY()

	/** Declared camera name for this stream. Default: empty when the source declares no name. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FString CameraName;

	/** What category of media this row describes; selects the ingest route. Default: Unknown. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	ECaptureManagerMediaCategory MediaCategory = ECaptureManagerMediaCategory::Unknown;

	/** Source file path pre-ingest, or the referenced asset path post-ingest. Default: empty. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FString FilePath;

	/** Declared container or codec string exactly as reported by the source. Default: empty. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FString Format;

	/**
	 * Rational frame rate. Mandatory for video: an invalid or implausible rate produces an Error finding
	 * and clears bIngestable. Default: 0/1000, which means no usable rate was resolved and must not be read
	 * as a real rate.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FFrameRate FrameRate = FFrameRate(0, 1000);

	/** Embedded start timecode. Default: 00:00:00:00. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FTimecode StartTimecode;

	/** Declared frame width in pixels. Default: 0, meaning resolution was not declared. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	int32 FrameWidth = 0;

	/** Declared frame height in pixels. Default: 0, meaning resolution was not declared. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	int32 FrameHeight = 0;

	/** Declared frame count. Default: 0, meaning no count was declared rather than an empty stream. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	int64 FrameCount = 0;

	/** Display rotation relative to the stored frame. Default: Unknown; do not assume Original. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	ECaptureManagerInspectionOrientation Orientation = ECaptureManagerInspectionOrientation::Unknown;

};

/**
 * A classified explanation for an inspection result. Findings are the only prose channel. Values remain
 * on stream fields; declared or observed values are never duplicated here as strings.
 */
USTRUCT(BlueprintType)
struct FCaptureManagerInspectionFinding
{
	GENERATED_BODY()

	/** Info, Warning, or Error. Default: Info. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	ECaptureManagerFindingSeverity Severity = ECaptureManagerFindingSeverity::Info;

	/** Machine-readable finding classification. Default: None. Branch on this, not on Message text. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	ECaptureManagerFindingKind Kind = ECaptureManagerFindingKind::None;

	/** Reflected identity of the affected field. Default: None. This is not a free-text field name. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	ECaptureManagerInspectedField Field = ECaptureManagerInspectedField::None;

	/** The affected camera when the finding is stream-specific. Default: empty, meaning an aggregate or call-level finding. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FString CameraName;

	/** Actionable human-readable explanation and next step. Do not duplicate declared or observed value strings here. Default: empty. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FString Message;
};

/**
 * Pre-ingest calibration file metadata only. This does not contain a UCameraCalibration asset and never
 * forces a calibration asset to load.
 */
USTRUCT(BlueprintType)
struct FCaptureManagerCalibrationMetadata
{
	GENERATED_BODY()

	/** Calibration file path declared by the take metadata. Default: empty, meaning no calibration file was declared. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FString Path;

	/** Calibration name declared by the take metadata. Default: empty. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FString Name;

	/** Calibration format from the extractor metadata; empty means it was not declared. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FString Format;
};

/**
 * Complete pre-ingest inspection for one resolved take. Call-level faults fail the async call; field-level
 * problems remain here as findings.
 */
USTRUCT(BlueprintType)
struct FCaptureManagerCapturedTakeInspection
{
	GENERATED_BODY()

	/** Canonical resolved archive, take-directory, or standalone video file path that was inspected. Default: empty. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FString ResolvedPath;

	/** True when ResolvedPath is a .cptake archive. Default: false. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	bool bIsArchive = false;

	/** Take slate declared by the take metadata; empty means no slate was declared. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FString Slate;

	/** Take number declared by the take metadata; zero is the native absence value. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	int64 TakeNumber = 0;

	/** Capture date and time declared by the take metadata. Optional absence is silent. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FDateTime CapturedAt;

	/** Bounded stream rows, maximum 64. Truncation is routing-critical: bIngestable becomes false and an Error finding is added. Default: empty. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	TArray<FCaptureManagerInspectionStream> Streams;

	/** Pre-ingest calibration file metadata, maximum 16 entries. Contains no UCameraCalibration asset. Default: empty. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	TArray<FCaptureManagerCalibrationMetadata> Calibrations;

	/** Whether the take presents exactly two paired camera streams. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	bool bStereoPair = false;

	/** Bounded classified findings, maximum 64. Truncation is evidence-only and leaves routing unchanged. Default: empty. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	TArray<FCaptureManagerInspectionFinding> Findings;

	/** Route selected from the recognized take kind. Default: Undetermined. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	ECaptureManagerIngestRoute SuggestedRoute = ECaptureManagerIngestRoute::Undetermined;

	/** True only when a safe route and all routing-critical evidence are available. Default: false. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	bool bIngestable = false;
};

/**
 * Headless inspection of an already-ingested UFootageCaptureData asset. Reports the asset's media
 * streams and calibration references as they are stored on the asset; nothing additional is loaded.
 */
USTRUCT(BlueprintType)
struct FCaptureManagerFootageCaptureInspection
{
	GENERATED_BODY()

	/** Path of the inspected UFootageCaptureData asset. Default: empty. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FString AssetPath;

	/** Bounded asset stream rows, maximum 64. Truncation produces a Warning. Default: empty. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	TArray<FCaptureManagerInspectionStream> Streams;

	/** Post-ingest UCameraCalibration asset references, maximum 16. Raw pre-ingest inspection never exposes these. Default: empty. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	TArray<TObjectPtr<UCameraCalibration>> Calibrations;

	/** Bounded post-ingest findings, maximum 64. Default: empty. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	TArray<FCaptureManagerInspectionFinding> Findings;

	/** Call-level fault for the synchronous post-ingest verb. Default: None. A non-None value means the payload is not usable. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	ECaptureManagerInspectionError Error = ECaptureManagerInspectionError::None;
};
