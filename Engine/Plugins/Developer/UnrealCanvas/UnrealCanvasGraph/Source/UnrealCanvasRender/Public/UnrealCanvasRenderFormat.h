// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "UnrealCanvasRenderFormat.generated.h"

/**
 * What a render writes per branch.
 *
 * MRG has native encoders for all three, which is why this is a choice of output node rather than a
 * pipeline: PNG frames plus an external ffmpeg pass would mean shipping and shelling out to a binary to
 * produce something the renderer already writes itself, and re-encoding lossless frames that never
 * needed to leave the process.
 *
 * A UENUM, and in a header of its own, so it can be a UPROPERTY on a Unreal Canvas node without turning
 * UnrealCanvasRenderCommon.h -- a plain, UHT-free header -- into a reflected one.
 */
UENUM()
enum class EUnrealCanvasSequenceRenderFormat : uint8
{
	/**
	 * One PNG per frame, per branch, through Unreal Canvas's own output node.
	 *
	 * What the MCP tools have always produced. Lossless, and the only format that keeps a data pass
	 * exact -- worth choosing when something downstream reads depth values rather than looking at them.
	 */
	PngFrames UMETA(DisplayName = "PNG Frames"),

	/**
	 * A single H.264 .mp4 per branch.
	 *
	 * The default, because it is what generative models take and what plays without a decode step of
	 * ours. Depth and Normal are encoded too, which matches what the web feeds models today; the depth
	 * normalisation they need is applied before the encode, by the pipeline's own pre-output hook.
	 */
	Mp4 UMETA(DisplayName = "MP4 (H.264)"),

	/** A single .tmv per branch -- tiled mipmap video, which is what makes scrubbing a large render cheap. */
	Tmv UMETA(DisplayName = "TMV"),
};
