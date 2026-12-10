// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimSequenceTransformProviderData.h"

class UAnimSequence;
class USkinnedAsset;

struct FAnimSequenceBoundsSweepSettings
{
	/** Samples per second. Zero or less samples every native frame. */
	float TargetSampleRate = 0.0f;

	/** If non-zero, sample native frames at this stride instead of using TargetSampleRate. */
	int32 SampleFrameStep = 0;

	/** Controls whether bounds are evaluated with the reference or animated root transform. */
	EAnimSequenceRootMotionMode RootMotionMode = EAnimSequenceRootMotionMode::RefPose;

	/** Whether to mirror each sampled pose before evaluating its bounds. */
	bool bMirrored = false;

	/**
	 * Immutable mirror data, owned by the caller for the duration of the synchronous sweep. A missing or invalid snapshot
	 * sweeps unmirrored even when bMirrored is true, matching how the renderer plays the sequence.
	 */
	const FAnimSequenceMirrorSnapshot* MirrorSnapshot = nullptr;
};

/**
 * Sweeps a sequence against the mesh physics asset bounds bodies and returns the union of the
 * body bounds over the sampled poses, the same bodies the GPU bounds fit evaluates. Only the
 * bounds bodies and their ancestors, plus their mirror partners when mirrored, are decompressed
 * and evaluated. Meshes without a physics asset sweep every bone position, unioned with the mesh bounds;
 * a physics asset without bounds bodies returns the mesh bounds. Returns false if no pose contributes.
 */
ENGINE_API bool BuildAnimSequencePhysicsBounds(
	UAnimSequence& Sequence,
	USkinnedAsset& SkinnedAsset,
	const FAnimSequenceBoundsSweepSettings& Settings,
	FBoxSphereBounds& OutBounds);
