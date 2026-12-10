// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "MediaToolset.generated.h"

class UToolCallAsyncResultImage;
class UToolCallAsyncResultImageArray;

/** Container metadata; frame count is estimated from duration and nominal frame rate. */
USTRUCT()
struct FMediaVideoInfo
{
	GENERATED_BODY()

	/** Duration in seconds; zero when the container does not declare one. */
	UPROPERTY()
	double DurationSeconds = 0.0;

	/** Encoded frame dimensions in pixels. */
	UPROPERTY()
	int32 Width = 0;

	UPROPERTY()
	int32 Height = 0;

	/** Nominal frames per second; zero when unknown. */
	UPROPERTY()
	double FrameRate = 0.0;

	UPROPERTY()
	int64 FrameCount = 0;

	UPROPERTY()
	bool bHasAudio = false;

	UPROPERTY()
	FString VideoCodec;
};

UCLASS(MinimalAPI)
class UToolCallAsyncResultMediaVideoInfo : public UAsyncFunctionResult
{
	GENERATED_BODY()
public:
	bool SetValue(FMediaVideoInfo&& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
	UPROPERTY()
	FMediaVideoInfo Value;
};

/** Reads images and samples video files. Paths resolve through FileSystemToolset, so native, Unreal virtual-content and plugin paths are all accepted. */
UCLASS(MinimalAPI)
class UMediaToolset : public UToolsetDefinition
{
	GENERATED_BODY()
public:
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;

	/** Reads up to 64 MiB of encoded PNG, JPEG, GIF, BMP, or WebP data without re-encoding.
	 * @param Path Native, Unreal virtual-content, or plugin file path.
	 */
	UFUNCTION(meta=(AICallable, AIAccessMode="Read"), Category="MediaToolset")
	static UToolCallAsyncResultImage* ReadImageFile(const FString& Path);

	/** Reads container metadata. Windows Media Foundation is required.
	 * @param Path Native, Unreal virtual-content, or plugin file path.
	 */
	UFUNCTION(meta=(AICallable, AIAccessMode="Read"), Category="MediaToolset")
	static UToolCallAsyncResultMediaVideoInfo* GetVideoInfo(const FString& Path);

	/** Samples midpoint-spaced frames over the video's known duration. Windows only.
	 * @param Path Native, Unreal virtual-content, or plugin file path.
	 * @param MaxFrames Maximum images; runtime limit is 30.
	 * @param MaxEdge Longest output edge in pixels, limited to 64-1568 without upscaling.
	 * @return JPEG images labeled with their actual presentation time in seconds.
	 */
	UFUNCTION(meta=(AICallable, AIAccessMode="Read"), Category="MediaToolset")
	static UToolCallAsyncResultImageArray* SkimVideo(const FString& Path, int32 MaxFrames = 12, int32 MaxEdge = 512);

	/** Samples midpoint-spaced frames in a time range. Windows only.
	 * @param Path Native, Unreal virtual-content, or plugin file path.
	 * @param StartSeconds Inclusive start, clamped to a known duration.
	 * @param EndSeconds Exclusive end, clamped to a known duration.
	 * @param MaxFrames Maximum images; runtime limit is 30.
	 * @param MaxEdge Longest output edge in pixels, limited to 64-1568 without upscaling.
	 * @return JPEG images labeled with their actual presentation time in seconds, without consecutive duplicates.
	 */
	UFUNCTION(meta=(AICallable, AIAccessMode="Read"), Category="MediaToolset")
	static UToolCallAsyncResultImageArray* SampleFrames(
		const FString& Path,
		double StartSeconds,
		double EndSeconds,
		int32 MaxFrames = 8,
		int32 MaxEdge = 1024);
};
