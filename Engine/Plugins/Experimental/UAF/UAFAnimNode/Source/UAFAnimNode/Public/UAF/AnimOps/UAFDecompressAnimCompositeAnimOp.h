// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimationAsset.h"
#include "Animation/AnimSequenceBase.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFDecompressAnimCompositeAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

class UAnimComposite;

namespace UE::UAF
{
	struct FUAFPoseAttributeRequestsView;
}

namespace UE::UAF
{
	/**
	 * FUAFDecompressAnimCompositeAnimOp
	 *
	 * Decompresses the data from an animation composite.
	 * Produces: values, notifies, and sync contribution.
	 */
	USTRUCT()
	struct FUAFDecompressAnimCompositeAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFDecompressAnimCompositeAnimOp)

		UE_API FUAFDecompressAnimCompositeAnimOp();

		// Initializes the AnimOp
		UE_API void Initialize(TObjectPtr<const UAnimComposite> AnimComposite, float StartTime, bool bIsLooping, bool bInterpolate, bool bExtractTrajectory);

		// Advances time by the specified delta
		UE_API ETypeAdvanceAnim AdvanceTime(float DeltaTime);

		// Returns the current animation composite being decompressed
		const UAnimComposite* GetAnimComposite() const;

		// Set the current time without ticking
		void SetCurrentTime(float Time);

		// Sets current time, previous time and the delta time record without ticking
		UE_API void SetSampleState(float InCurrentTime, const FDeltaTimeRecord& InDeltaTimeRecord);

		// Returns the current time being sampled
		float GetCurrentTime() const;

		// Returns the previous time being sampled
		float GetPreviousTime() const;

		// Returns the animation composite duration
		float GetDuration() const;

		// Returns how time was advanced in the last call to AdvanceTime(..)
		ETypeAdvanceAnim GetTimeAdvanceResult() const;

		// Returns whether or not this AnimOp is looping
		bool IsLooping() const;

		// Sets the total blend weight + blending-out state captured during update
		void SetCapturedNotifyState(float InWeight, bool bInIsBlendingOut);

		// Sets whether this op emits the composite's notifies during the notify pass. These include segment notifies.
		void SetExtractNotifies(bool bInExtractNotifies);

		// Leaves the root bone animated even when the segment sequence has Force Root Lock enabled. Set this
		// only when the caller takes over root bone handling and pins the root itself.
		void SetSuppressForceRootLock(bool bInSuppressForceRootLock);

		// Sets the pose-attribute requests view to fulfill during value evaluation. Bound by the
		// owning node during its update; lifetime externally managed (valid through the frame).
		void SetPoseAttributeRequestsView(const FUAFPoseAttributeRequestsView* InRequestsView);

		// Extract a composite-local interval, including segment boundaries and optional composite loops.
		UE_API FTransform ExtractRootMotion(float StartTime, float DeltaTime, bool bAllowLooping) const;

		// FUAFAnimOp impl
		UE_API virtual void NetSerialize(FArchive& Ar) override;
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;
		UE_API virtual void EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator) override;

	private:
		// Animation composite to sample. Its segments supply the keyframes.
		UPROPERTY(VisibleAnywhere, Category = Properties)
		TObjectPtr<const UAnimComposite> AnimComposite;

		/** Delta time range required for root motion extraction **/
		FDeltaTimeRecord DeltaTimeRecord;

		// The current playback position within the animation composite.
		UPROPERTY(VisibleAnywhere, Category = Properties)
		float CurrentTime = 0.0f;

		// The previous playback position within the animation composite.
		UPROPERTY(VisibleAnywhere, Category = Properties)
		float PreviousTime = 0.0f;

		// The animation composite duration
		UPROPERTY(VisibleAnywhere, Category = Properties)
		float Duration = 0.0f;

		// How time advanced in the last call to AdvanceTime(..)
		UPROPERTY(VisibleAnywhere, Category = Properties)
		TEnumAsByte<ETypeAdvanceAnim> TimeAdvanceResult = ETAA_Default;

		// Whether to interpolate or step the animation composite.
		// Only used when the sample time is used.
		UPROPERTY(VisibleAnywhere, Category = Properties)
		bool bInterpolate = false;

		// Whether to extract trajectory or not
		UPROPERTY(VisibleAnywhere, Category = Properties)
		bool bExtractTrajectory = false;

		UPROPERTY(VisibleAnywhere, Category = Properties)
		bool bIsLooping = false;

		// Whether this op emits the composite's notifies during the notify pass.
		UPROPERTY(VisibleAnywhere, Category = Properties)
		bool bExtractNotifies = true;

		// Whether to leave the root bone animated despite the Force Root Lock setting of the segment sequence.
		UPROPERTY(VisibleAnywhere, Category = Properties)
		bool bSuppressForceRootLock = false;

		// Total blend weight captured from the update context. For notify filtering.
		float CapturedNotifyWeight = 1.0f;

		// Blend out state captured from the update context. For notify filtering.
		bool bCapturedNotifyIsBlendingOut = false;

		// Pose-attribute requests to fulfill during evaluation, bound by the owning node.
		const FUAFPoseAttributeRequestsView* PoseAttributeRequestsView = nullptr;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline void FUAFDecompressAnimCompositeAnimOp::SetCapturedNotifyState(float InWeight, bool bInIsBlendingOut)
	{
		CapturedNotifyWeight = InWeight;
		bCapturedNotifyIsBlendingOut = bInIsBlendingOut;
	}

	inline void FUAFDecompressAnimCompositeAnimOp::SetExtractNotifies(bool bInExtractNotifies)
	{
		bExtractNotifies = bInExtractNotifies;
	}

	inline void FUAFDecompressAnimCompositeAnimOp::SetSuppressForceRootLock(bool bInSuppressForceRootLock)
	{
		bSuppressForceRootLock = bInSuppressForceRootLock;
	}

	inline void FUAFDecompressAnimCompositeAnimOp::SetPoseAttributeRequestsView(const FUAFPoseAttributeRequestsView* InRequestsView)
	{
		PoseAttributeRequestsView = InRequestsView;
	}

	inline const UAnimComposite* FUAFDecompressAnimCompositeAnimOp::GetAnimComposite() const
	{
		return AnimComposite;
	}

	inline float FUAFDecompressAnimCompositeAnimOp::GetCurrentTime() const
	{
		return CurrentTime;
	}

	inline float FUAFDecompressAnimCompositeAnimOp::GetPreviousTime() const
	{
		return PreviousTime;
	}

	inline float FUAFDecompressAnimCompositeAnimOp::GetDuration() const
	{
		return Duration;
	}

	inline ETypeAdvanceAnim FUAFDecompressAnimCompositeAnimOp::GetTimeAdvanceResult() const
	{
		return TimeAdvanceResult;
	}

	inline bool FUAFDecompressAnimCompositeAnimOp::IsLooping() const
	{
		return bIsLooping;
	}
}

#undef UE_API
