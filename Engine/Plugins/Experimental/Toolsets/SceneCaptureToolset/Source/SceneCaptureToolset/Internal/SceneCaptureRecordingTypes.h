// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Math/IntPoint.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "SceneCaptureWorldInfo.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"

#include "SceneCaptureRecordingTypes.generated.h"

class UWorld;

/** Which viewport a recording captures. */
UENUM()
enum class ESceneCaptureRecordingSource : uint8
{
	/** The Game viewport, or a PIE instance's viewport. Requires World. */
	GameViewport,
	/** An editor viewport as the user sees it, including editor overlays. Editor builds only. */
	EditorViewport,
};

/** What hosts an editor viewport. */
UENUM()
enum class ESceneCaptureViewportKind : uint8
{
	/** A level editor viewport. */
	LevelEditor,
	/** An asset editor's viewport, such as the Static Mesh or Skeletal Mesh Editor's preview. */
	AssetEditor,
};

/** An open editor viewport, from ListEditorViewports. */
USTRUCT()
struct FSceneCaptureEditorViewport
{
	GENERATED_BODY()

	/**
	 * Pass as Options.ViewportId to record this viewport, or as CaptureEditorViewport's ViewportId to capture it.
	 * Valid while the viewport stays open, and never reused, even by a later editor session.
	 */
	UPROPERTY()
	FGuid ViewportId;

	/** Whether a level editor or an asset editor hosts the viewport. */
	UPROPERTY()
	ESceneCaptureViewportKind Kind = ESceneCaptureViewportKind::LevelEditor;

	/** A name for the user, e.g. "Level Viewport (Perspective)" or "SK_Mannequin (Skeletal Mesh Editor)". */
	UPROPERTY()
	FString DisplayName;

	/** For an asset editor, the object path of the asset it edits, e.g. /Engine/BasicShapes/Cube.Cube. Empty for level viewports and when unknown. */
	UPROPERTY()
	FString AssetPath;

	/** The viewport's size in pixels. */
	UPROPERTY()
	FIntPoint Size = FIntPoint::ZeroValue;

	/**
	 * The viewport the user last interacted with while it is shown. Pass its ViewportId to record or capture what the
	 * user is looking at.
	 */
	UPROPERTY()
	bool bIsLastInteracted = false;

	/** Shown and presenting frames now. */
	UPROPERTY()
	bool bIsVisible = false;
};

/** Why a recording ended. */
UENUM()
enum class ESceneCaptureRecordingStopReason : uint8
{
	/** StopViewportRecording, RecordViewport's duration, or the user's Stop control. */
	Requested,
	/** MaxDurationSeconds was reached. */
	DurationLimit,
	/** The viewport went away. Hiding it does not end a recording; the video has a gap instead. */
	ViewportClosed,
	/** Free disk space fell below r.SceneCaptureToolset.RecordingMinFreeDiskMB. */
	DiskSpace,
	/** The recording could not be saved; the result error or Warnings say why. */
	Error,
	/** The user pressed Cancel on the recording indicator; nothing was written. */
	CanceledByUser,
};

/** What to record and how. */
USTRUCT()
struct FSceneCaptureRecordingOptions
{
	GENERATED_BODY()

	/** Which viewport to record. */
	UPROPERTY(EditAnywhere, Category = "SceneCaptureToolset")
	ESceneCaptureRecordingSource Source = ESceneCaptureRecordingSource::GameViewport;

	/** A PIE or Game world from ListWorlds. Required for GameViewport, ignored otherwise. */
	UPROPERTY(EditAnywhere, Category = "SceneCaptureToolset")
	TObjectPtr<UWorld> World;

	/**
	 * Optional. A ViewportId from ListEditorViewports. Unset records the active level viewport. Ignored for
	 * GameViewport.
	 */
	UPROPERTY(EditAnywhere, Category = "SceneCaptureToolset")
	FGuid ViewportId;

	/** Longest output edge in pixels. Frames keep their aspect and are never upscaled. */
	UPROPERTY(EditAnywhere, Category = "SceneCaptureToolset")
	int32 MaxResolution = 1280;

	/** Frames per second to capture. 0 captures every frame the viewport presents. */
	UPROPERTY(EditAnywhere, Category = "SceneCaptureToolset")
	float FrameRate = 15.f;

	/** The recording stops itself at this duration. */
	UPROPERTY(EditAnywhere, Category = "SceneCaptureToolset")
	float MaxDurationSeconds = 60.f;
};

/** A finalized recording. */
USTRUCT()
struct FSceneCaptureRecordingResult
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid RecordingId;

	/**
	 * Virtual path of the recorded MP4 under /Saved/Recordings. Older recordings are deleted to stay under a disk
	 * budget, so copy a file elsewhere to keep it.
	 */
	UPROPERTY()
	FString FilePath;

	/** Absolute path of the same file on disk. */
	UPROPERTY()
	FString FilesystemPath;

	/** What was recorded: the editor viewport's DisplayName from ListEditorViewports, or the game viewport's world. */
	UPROPERTY()
	FString ViewportName;

	/** Encoded frame width in pixels. */
	UPROPERTY()
	int32 Width = 0;

	/** Encoded frame height in pixels. */
	UPROPERTY()
	int32 Height = 0;

	/**
	 * Length of the video, through the end of its last frame. Shorter than the time recorded when the encoder shortened
	 * long stretches without new frames; Warnings then say where and by how much.
	 */
	UPROPERTY()
	double DurationSeconds = 0.0;

	/**
	 * Distinct frames captured and handed to the encoder. A constant-rate encoder repeats frames to fill time, so the
	 * file can hold more frames than this.
	 */
	UPROPERTY()
	int32 FrameCount = 0;

	/** Frames captured but dropped because encoding fell behind; see Warnings. */
	UPROPERTY()
	int32 DroppedFrameCount = 0;

	/** FrameCount over DurationSeconds. */
	UPROPERTY()
	double AchievedFrameRate = 0.0;

	UPROPERTY()
	ESceneCaptureRecordingStopReason StopReason = ESceneCaptureRecordingStopReason::Requested;

	/** The recorded world, for GameViewport. Its World is unset for PIE; MapPath and PIEInstance identify it. */
	UPROPERTY()
	TOptional<FSceneCaptureWorldInfo> World;

	/** Anything that changed what was recorded or kept. */
	UPROPERTY()
	TArray<FString> Warnings;
};

/** A recording from this session: the active one, or one that has ended. */
USTRUCT()
struct FSceneCaptureRecordingStatus
{
	GENERATED_BODY()

	/** Pass to StopViewportRecording. Never reused, even by a later editor session. */
	UPROPERTY()
	FGuid RecordingId;

	UPROPERTY()
	ESceneCaptureRecordingSource Source = ESceneCaptureRecordingSource::GameViewport;

	/** What is being recorded: the editor viewport's DisplayName from ListEditorViewports, or the game viewport's world. */
	UPROPERTY()
	FString ViewportName;

	/** Capturing. False once stopped, including while finalizing. */
	UPROPERTY()
	bool bActive = false;

	/** Stopped, and the file is still being written. */
	UPROPERTY()
	bool bFinalizing = false;

	/** Output frame width in pixels. */
	UPROPERTY()
	int32 Width = 0;

	/** Output frame height in pixels. */
	UPROPERTY()
	int32 Height = 0;

	/** Time since the recording started, frozen once capture stops. */
	UPROPERTY()
	double ElapsedSeconds = 0.0;

	/** Why the recording ended, once bActive is false. */
	UPROPERTY()
	ESceneCaptureRecordingStopReason StopReason = ESceneCaptureRecordingStopReason::Requested;

	/** Set once the recording has finalized: the same value StopViewportRecording returns. */
	UPROPERTY()
	TOptional<FSceneCaptureRecordingResult> Result;

	/** Why the recording produced no file, when it produced none. */
	UPROPERTY()
	FString Error;
};

/** Async result of StopViewportRecording and RecordViewport. */
UCLASS(MinimalAPI)
class UToolCallAsyncResultSceneCaptureRecording : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	bool SetValue(FSceneCaptureRecordingResult&& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}

	UPROPERTY()
	FSceneCaptureRecordingResult Value;
};
