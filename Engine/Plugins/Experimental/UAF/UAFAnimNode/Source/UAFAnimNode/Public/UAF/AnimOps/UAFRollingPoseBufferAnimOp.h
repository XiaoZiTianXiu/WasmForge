// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/CircularBuffer.h"
#include "CoreTypes.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/ValueRuntime/PoseValueBundleSnapshot.h"

#include "UAFRollingPoseBufferAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// A pose recorded into a FUAFRollingPoseBuffer.
	struct FUAFRecordedPose
	{
		FPoseValueBundleSnapshot Pose;

		// Delta time of the update that produced Pose.
		// This is the interval since the recording before it.
		float DeltaTime = 0.0f;
	};

	// The most recent poses recorded by a FUAFRollingPoseBufferAnimOp, one per evaluation.
	// Once full, each new recording replaces the oldest one.
	class FUAFRollingPoseBuffer
	{
	public:
		UE_API explicit FUAFRollingPoseBuffer(int32 InCapacity = 2);

		// Sets how many poses are kept and discards everything recorded so far.
		// The circular buffer rounds the capacity up to the next power of two.
		UE_API void SetCapacity(int32 InCapacity);

		int32 GetCapacity() const;

		// How many poses are recorded, at most the capacity.
		int32 Num() const;

		// Returns the pose recorded FramesAgo recordings before the newest one, 0 being the newest.
		// Returns nullptr when fewer poses than that are recorded.
		[[nodiscard]] UE_API const FUAFRecordedPose* GetRecordedPose(int32 FramesAgo = 0) const;

		// Copies InPose in as the newest recording, replacing the oldest one once the buffer is full.
		UE_API void Record(const FPoseValueBundle& InPose, float InDeltaTime);

		// Discards every recording and releases the poses they hold, keeping the capacity.
		UE_API void Reset();

	private:
		// Entries are reused in place as the buffer wraps around.
		TCircularBuffer<FUAFRecordedPose> RecordedPoses;

		// Index of the newest recording, only meaningful while NumRecorded > 0.
		uint32 NewestIndex = 0;

		int32 NumRecorded = 0;
	};

	inline int32 FUAFRollingPoseBuffer::GetCapacity() const
	{
		return static_cast<int32>(RecordedPoses.Capacity());
	}

	inline int32 FUAFRollingPoseBuffer::Num() const
	{
		return NumRecorded;
	}

	// Records the pose on top of the evaluation stack into a FUAFRollingPoseBuffer, leaving the stack unchanged.
	USTRUCT()
	struct FUAFRollingPoseBufferAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFRollingPoseBufferAnimOp)

		UE_API FUAFRollingPoseBufferAnimOp();
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

		// Sets the buffer to record into.
		UE_API void SetPoseBuffer(FUAFRollingPoseBuffer* InPoseBuffer);

		// Sets the delta time stored with the next recording.
		// The owning node sets it each update, before the op evaluates.
		UE_API void SetDeltaTime(float InDeltaTime);

	private:
		// The buffer to record into. Not owned, must outlive this AnimOp.
		FUAFRollingPoseBuffer* PoseBuffer = nullptr;

		float DeltaTime = 0.0f;
	};
}

#undef UE_API
