// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFRollingPoseBufferAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"

namespace UE::UAF
{
	FUAFRollingPoseBuffer::FUAFRollingPoseBuffer(int32 InCapacity)
		// The value constructor, the capacity-only one zero-fills elements instead of constructing them.
		: RecordedPoses(FMath::Max(InCapacity, 1), FUAFRecordedPose())
	{
		ensureMsgf(InCapacity > 0, TEXT("A rolling pose buffer needs room for at least one pose."));
	}

	void FUAFRollingPoseBuffer::SetCapacity(int32 InCapacity)
	{
		ensureMsgf(InCapacity > 0, TEXT("A rolling pose buffer needs room for at least one pose."));
		RecordedPoses = TCircularBuffer<FUAFRecordedPose>(FMath::Max(InCapacity, 1), FUAFRecordedPose());
		Reset();
	}

	const FUAFRecordedPose* FUAFRollingPoseBuffer::GetRecordedPose(int32 FramesAgo) const
	{
		if (FramesAgo < 0 || FramesAgo >= NumRecorded)
		{
			return nullptr;
		}

		// The buffer masks the index, so stepping back past the start wraps around to the end.
		return &RecordedPoses[NewestIndex - static_cast<uint32>(FramesAgo)];
	}

	void FUAFRollingPoseBuffer::Record(const FPoseValueBundle& InPose, float InDeltaTime)
	{
		NewestIndex = (NumRecorded > 0) ? RecordedPoses.GetNextIndex(NewestIndex) : 0;
		NumRecorded = FMath::Min(NumRecorded + 1, GetCapacity());

		// SetPose reallocates the snapshot's storage on every copy, so recording costs an allocation per call.
		FUAFRecordedPose& Recording = RecordedPoses[NewestIndex];
		Recording.Pose.SetPose(InPose);
		Recording.DeltaTime = InDeltaTime;
	}

	void FUAFRollingPoseBuffer::Reset()
	{
		for (uint32 Index = 0; Index < RecordedPoses.Capacity(); ++Index)
		{
			RecordedPoses[Index] = FUAFRecordedPose();
		}

		NewestIndex = 0;
		NumRecorded = 0;
	}

	FUAFRollingPoseBufferAnimOp::FUAFRollingPoseBufferAnimOp()
	: FUAFAnimOp(1, 1)
	{
		InitializeAs<FUAFRollingPoseBufferAnimOp>();
	}

	void FUAFRollingPoseBufferAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		if (!ensure(PoseBuffer))
		{
			return;
		}

		if (const FPoseValueBundleCoWRef* Top = Evaluator.GetEvaluationStack().Peek())
		{
			PoseBuffer->Record(Top->Get(), DeltaTime);
		}
	}

	void FUAFRollingPoseBufferAnimOp::SetPoseBuffer(FUAFRollingPoseBuffer* InPoseBuffer)
	{
		PoseBuffer = InPoseBuffer;
	}

	void FUAFRollingPoseBufferAnimOp::SetDeltaTime(float InDeltaTime)
	{
		DeltaTime = InDeltaTime;
	}
}
