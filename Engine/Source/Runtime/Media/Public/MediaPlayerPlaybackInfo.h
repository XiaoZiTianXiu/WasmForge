// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "UObject/ObjectMacros.h"

#include "MediaPlayerPlaybackInfo.generated.h"

/** Video frame delivery of a media player, measured over the last second and refreshed four times a second. */
USTRUCT(meta = (PythonType))
struct FMediaPlayerPlaybackStats
{
	GENERATED_BODY()

	/**
	 * Video frames per second that reached the player's sinks, such as its media textures, over the last second.
	 * Compare it with the video track's frame rate. Zero until two frames are delivered after an open, seek or flush.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	float DeliveredVideoFrameRate = 0.0f;

	/**
	 * Video frames the player did not have ready in time, over the last second: discarded because their time had passed, or
	 * never loaded. Frames lost only because an engine frame lasts longer than a video frame are not counted: they show as a
	 * delivered rate below the source's.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NumDroppedVideoFrames = 0;

	/** Dropped video frames since the media was opened, or since the last seek or flush. */
	UPROPERTY(meta = (PythonReadOnly))
	int64 TotalDroppedVideoFrames = 0;

	/** Engine frames where the shown video frame had expired and no newer frame was available, over the last second. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NumStarvedVideoFrames = 0;

	/** Starved video frames since the media was opened, or since the last seek or flush. */
	UPROPERTY(meta = (PythonReadOnly))
	int64 TotalStarvedVideoFrames = 0;
};

/** How a playback info value should be read, ex: to color it in an overlay. */
UENUM(meta = (PythonType))
enum class EMediaPlaybackInfoStatus : uint8
{
	/** Nothing to point out. */
	Normal,
	/** Playback is degraded, ex: frames are being dropped. */
	Warning,
	/** Playback is failing, ex: no frames are being delivered. */
	Error
};

/** One labeled value, ex: "Dropped" / "3/s (12)". */
USTRUCT(meta = (PythonType))
struct FMediaPlaybackInfoRow
{
	GENERATED_BODY()

	/** What the value is, ex: "Dropped". Rows with the same label in the same section are the same value across players. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Label;

	/** The value, formatted to read, ex: "3/s (12)". Keep it short: an overlay shows it in a table cell. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Value;

	/** How the value should be read. */
	UPROPERTY(meta = (PythonReadOnly))
	EMediaPlaybackInfoStatus Status = EMediaPlaybackInfoStatus::Normal;
};

/**
 * A group of human readable diagnostics under a title, ex: "Video" or the name of a player plugin, for debug overlays and
 * tools.
 *
 * The values are text meant to be read, not parsed: they are formatted by the player and can change between versions.
 */
USTRUCT(meta = (PythonType))
struct FMediaPlaybackInfoSection
{
	GENERATED_BODY()

	/** Creates a section with no title and no rows. */
	FMediaPlaybackInfoSection() = default;

	/**
	 * Creates an empty section.
	 *
	 * @param InTitle Name of the group, ex: "Video".
	 */
	explicit FMediaPlaybackInfoSection(FString InTitle)
		: Title(MoveTemp(InTitle))
	{
	}

	/** Name of the group, ex: "Video". */
	UPROPERTY(meta = (PythonReadOnly))
	FString Title;

	/** The section's values, in the order to show them. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FMediaPlaybackInfoRow> Rows;

	/**
	 * Add a row at the end of the section.
	 *
	 * @param InLabel What the value is, ex: "Dropped".
	 * @param InValue The value, formatted to read.
	 * @param InStatus How the value should be read.
	 * @return The added row.
	 */
	FMediaPlaybackInfoRow& AddRow(FString InLabel, FString InValue, EMediaPlaybackInfoStatus InStatus = EMediaPlaybackInfoStatus::Normal)
	{
		FMediaPlaybackInfoRow& Row = Rows.AddDefaulted_GetRef();
		Row.Label = MoveTemp(InLabel);
		Row.Value = MoveTemp(InValue);
		Row.Status = InStatus;
		return Row;
	}
};
