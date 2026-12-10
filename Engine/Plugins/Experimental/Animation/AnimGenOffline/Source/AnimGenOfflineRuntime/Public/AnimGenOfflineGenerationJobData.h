// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Math/Transform.h"
#include "AnimGenOfflineMovementSource.h"
#include <atomic>

// Plain data passed into a pose generator's inference phase. Holds no UObject pointers, so it can be
// safely copied onto a worker thread. Generators read the typed trajectory fields and the free form
// parameter bags, so a new model does not need to subclass this.
struct FAnimGenOfflineInferenceInput
{
	// Authoritative number of frames to generate at the model frame rate.
	int32 NumFramesToGenerate = 0;

	// The frame rate (fps) the model operates at.
	int32 ModelFrameRate = 0;

	// Selects the generated movement or the sampled input trajectory.
	EAnimGenOfflineMovementSource MovementSource = EAnimGenOfflineMovementSource::Sequencer;

	// True when the finalize should derive the trajectory from the generated root motion and flag the
	// frame data to drive the actor's transform track. Only meaningful with GeneratedAnimation movement.
	bool bMoveActorWithAnimation = false;

	// Number of variations the model should generate in one batched call. The worker transport packs
	// them variation-major into its output buffers and clamps the count to the buffer capacity.
	int32 NumVariations = 1;

	// Trajectory in the model coordinate system. Positions are NumFrames*3 xyz, orientations are
	// NumFrames*4 wxyz, matching what the Python model expects.
	TArray<float> TrajectoryPositions;
	TArray<float> TrajectoryOrientations;

	// The root trajectory in Unreal Engine space, one transform per frame. Used during finalize to
	// rebase the generated root, so it is carried as transforms rather than raw floats.
	TArray<FTransform> RootTrajectoryTransforms;

	// Transform of the first trajectory keyframe, applied to the root during finalize.
	FTransform InitialTransform = FTransform::Identity;

	// Free form parameters so a generator can pass model specific values without subclassing.
	TMap<FString, float> FloatParams;
	TMap<FString, int32> IntParams;
	TMap<FString, bool> BoolParams;
	TMap<FString, FString> StringParams;

	// Free form array parameters, serialized into the request JSON as native arrays. For model
	// specific inputs like constraint keyframes that are too small to justify shared memory.
	TMap<FString, TArray<float>> FloatArrayParams;
	TMap<FString, TArray<int32>> IntArrayParams;
	TMap<FString, TArray<FString>> StringArrayParams;
};

// Plain data returned from a pose generator's inference phase. Mirrors the raw arrays the Python
// bridge produces before forward kinematics. Holds no UObject pointers.
struct FAnimGenOfflineInferenceOutput
{
	// 0 means success, matching UAnimGenOfflinePoseGeneratorEditor::IsPythonSuccess.
	int32 ResultCode = -1;

	int32 NumFrames = 0;
	int32 FrameRate = 0;

	// Number of variations packed variation-major into the bulk arrays below. Workers that predate
	// variations never report a count, which reads back as one variation.
	int32 NumVariations = 1;

	// Raw model output. BoneNames are the model joint names. Positions (xyz) and rotations (xyzw) are
	// bone major as [BoneIndex * NumFrames + Frame], holding NumVariations consecutive single-variation
	// blocks in that layout, the input layout FAnimGenOfflineBoneMath::BuildLocalMatrices consumes
	// (its output matrices are frame major).
	TArray<FString> BoneNames;
	TArray<float> PositionValues;
	TArray<float> RotationValues;

	// Foot contact flags, dense and frame major as Flags[Frame*NumPoints + Point], holding NumVariations
	// consecutive single-variation blocks in that layout.
	TArray<FString> ContactPointNames;
	TArray<uint8> ContactFlags;

	// Foot pair indices into ContactPointNames, rear (ankle) to front (ball/toe).
	TArray<int32> ContactRearIndices;
	TArray<int32> ContactFrontIndices;

	// Optional human readable error from the model, surfaced on failure.
	FString ErrorMessage;

	// Copy one variation out of a variation-major multi-variation output as a single-variation output, so
	// per-variation consumers like FinalizeFrameData stay unaware of the packing. Names and metadata are
	// shared, except NumVariations, which the returned single-variation output reports as one, and
	// ResultCode plus ErrorMessage, which a failed unpack replaces with its own validation error.
	FAnimGenOfflineInferenceOutput MakeVariationOutput(int32 VariationIndex) const
	{
		FAnimGenOfflineInferenceOutput VariationOutput;
		VariationOutput.ResultCode = ResultCode;
		VariationOutput.NumFrames = NumFrames;
		VariationOutput.FrameRate = FrameRate;
		VariationOutput.NumVariations = 1;
		VariationOutput.BoneNames = BoneNames;
		VariationOutput.ContactPointNames = ContactPointNames;
		VariationOutput.ContactRearIndices = ContactRearIndices;
		VariationOutput.ContactFrontIndices = ContactFrontIndices;
		VariationOutput.ErrorMessage = ErrorMessage;

		// A failed parent forwards its own code and message with empty bulk arrays, since whatever the
		// bulk buffers hold after a failure cannot be trusted.
		if (ResultCode != 0)
		{
			return VariationOutput;
		}

		// An out-of-range request means a caller bug or a stale count, surfaced as a failure instead
		// of silently substituting another variation's data. A non-positive count reads as one.
		const int32 EffectiveNumVariations = FMath::Max(NumVariations, 1);
		if (VariationIndex < 0 || VariationIndex >= EffectiveNumVariations)
		{
			VariationOutput.ResultCode = -1;
			VariationOutput.ErrorMessage = FString::Printf(TEXT("Variation %d was requested from an output holding %d variations."), VariationIndex, EffectiveNumVariations);
			return VariationOutput;
		}

		// The multiplications run in 64 bit because the counts originate from the worker and rogue
		// values could overflow int32, which would corrupt the block offsets below.
		const int64 PositionCount = static_cast<int64>(NumFrames) * BoneNames.Num() * 3;
		const int64 RotationCount = static_cast<int64>(NumFrames) * BoneNames.Num() * 4;
		const int64 ContactFlagCount = static_cast<int64>(NumFrames) * ContactPointNames.Num();

		// A success without frames or bones, or a bulk array shorter than the counts promise, is a
		// packing mismatch, surfaced as a failure so the caller cannot mistake a data-less variation
		// for a successful one.
		if (NumFrames <= 0 || BoneNames.IsEmpty() ||
			PositionValues.Num() < (VariationIndex + 1) * PositionCount ||
			RotationValues.Num() < (VariationIndex + 1) * RotationCount ||
			ContactFlags.Num() < (VariationIndex + 1) * ContactFlagCount)
		{
			VariationOutput.ResultCode = -1;
			VariationOutput.ErrorMessage = FString::Printf(TEXT("The inference output arrays are too small for variation %d of %d."), VariationIndex, EffectiveNumVariations);
			return VariationOutput;
		}

		VariationOutput.PositionValues.Append(PositionValues.GetData() + VariationIndex * PositionCount, static_cast<int32>(PositionCount));
		VariationOutput.RotationValues.Append(RotationValues.GetData() + VariationIndex * RotationCount, static_cast<int32>(RotationCount));
		VariationOutput.ContactFlags.Append(ContactFlags.GetData() + VariationIndex * ContactFlagCount, static_cast<int32>(ContactFlagCount));

		return VariationOutput;
	}
};

// Non-owning view of a cancel flag the worker polls. The owner keeps the atomic alive for the call.
struct FAnimGenOfflineCancelToken
{
	FAnimGenOfflineCancelToken() = default;

	explicit FAnimGenOfflineCancelToken(const std::atomic<bool>& InFlag)
		: Flag(&InFlag)
	{
	}

	bool IsCancelRequested() const
	{
		return Flag != nullptr && Flag->load(std::memory_order_relaxed);
	}

private:
	const std::atomic<bool>* Flag = nullptr;
};

// Non-owning sink the worker writes 0..1 progress into. The owner keeps the atomic alive for the call.
struct FAnimGenOfflineProgressSink
{
	FAnimGenOfflineProgressSink() = default;

	explicit FAnimGenOfflineProgressSink(std::atomic<float>& InProgress)
		: Progress(&InProgress)
	{
	}

	void Report(float Value) const
	{
		if (Progress != nullptr)
		{
			Progress->store(Value, std::memory_order_relaxed);
		}
	}

private:
	std::atomic<float>* Progress = nullptr;
};
