// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimSequenceTransformProviderData.h"
#include "Templates/SharedPointer.h"
#include "UObject/ObjectKey.h"

class UAnimSequence;

struct FAnimSequenceRootTrack
{
	TArray<FQuat4f> Rotations;
	TArray<FVector3f> Translations;
	float PlayLength = 0.0f;
	bool bStepInterpolation = false;

	ENGINE_API FTransform Sample(float Time) const;
	ENGINE_API FTransform ExtractRootMotionFromRange(float StartTime, float EndTime) const;
	ENGINE_API FTransform ExtractRootMotion(float StartPosition, float DeltaPosition, bool bLooping) const;

	static ENGINE_API TUniquePtr<FAnimSequenceRootTrack> Bake(const UAnimSequence& Sequence);
};

class FAnimSequenceRootTrackCache
{
public:
	enum class EResult : uint8
	{
		Ready,
		Pending,
		Unavailable,
	};

	static ENGINE_API FAnimSequenceRootTrackCache& Get();

	ENGINE_API EResult FindOrBake(const UAnimSequence& Sequence, TSharedPtr<const FAnimSequenceRootTrack>& OutTrack);
	ENGINE_API int32 GetNumLiveEntries() const;

private:
	using FKey = TObjectKey<UAnimSequence>;

	void RemoveExpired(const FKey& Key);

	mutable FCriticalSection Mutex;
	TMap<FKey, TWeakPtr<const FAnimSequenceRootTrack>> Entries;
};

/** How far one track moved during a frame, relative to its instance (see UAnimSequenceTransformProviderDataInstance::GetRootMotion). */
struct FAnimSequenceRootMotion
{
	FQuat4f Rotation = FQuat4f::Identity;
	FVector3f Translation = FVector3f::ZeroVector;

	FTransform ToTransform() const
	{
		return FTransform(FQuat(Rotation), FVector(Translation));
	}

	static FAnimSequenceRootMotion FromTransform(const FTransform& Transform)
	{
		FAnimSequenceRootMotion Result;
		Result.Rotation = FQuat4f(Transform.GetRotation());
		Result.Translation = FVector3f(Transform.GetTranslation());
		return Result;
	}
};

namespace UE::AnimSequenceTrack
{
	struct FRootMotionSlot
	{
		TSharedPtr<const FAnimSequenceRootTrack> Track;
		float PlayLength = 0.0f;
		bool bMirrored = false;
	};

	struct FRootMotionContext
	{
		TConstArrayView<FRootMotionSlot> Slots;
		EAxis::Type MirrorAxis = EAxis::None;
	};

	ENGINE_API FTransform EvaluateLayerRootMotion(
		const FRootMotionContext& Context,
		const FAnimSequenceTrackPackedData& Target,
		const FAnimSequenceTrackBlendState* BlendState,
		const FAnimSequenceTrackPackedData* PreviousTarget,
		double TimeA,
		double TimeB);

	struct FLayerRootMotion
	{
		FTransform Delta = FTransform::Identity;
		float Weight = 0.0f;
	};

	ENGINE_API FTransform ComposeRootMotion(TConstArrayView<FLayerRootMotion> Layers);

	/** Mirrors a movement across the given axis, the way a mirror table mirrors a pose. */
	ENGINE_API FTransform MirrorRootMotion(const FTransform& Delta, EAxis::Type MirrorAxis);
}

struct FAnimSequenceRootMotionState
{
	TArray<UE::AnimSequenceTrack::FRootMotionSlot> Slots;
	TArray<float> LayerRootWeights;
	EAxis::Type MirrorAxis = EAxis::None;
	TArray<int32> PendingSlots;

	double AnchorTime = 0.0;
	double EndTime = 0.0;

	UE::AnimSequenceTrack::FRootMotionContext MakeContext() const
	{
		UE::AnimSequenceTrack::FRootMotionContext Context;
		Context.Slots = Slots;
		Context.MirrorAxis = MirrorAxis;
		return Context;
	}
};
