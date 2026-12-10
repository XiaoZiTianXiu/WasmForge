// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/FrameNumber.h"
#include "AnimGenOfflineTargetPoseData.generated.h"

// End effectors that can be authored as sparse targets, as a bitmask so one frame can carry several.
// This is the complete set the model supports, any other joint has to be authored as a target pose.
UENUM(BlueprintType, Flags, meta = (Bitflags, UseEnumValuesAsMaskValuesInEditor = "true"))
enum class EAnimGenOfflineEffector : uint8
{
	None = 0,
	LeftHand = 1 << 0,
	RightHand = 1 << 1,
	LeftFoot = 1 << 2,
	RightFoot = 1 << 3,
	Hips = 1 << 4
};
ENUM_CLASS_FLAGS(EAnimGenOfflineEffector);

namespace UE::AnimGenOffline
{
	// The enum's single-bit values, to walk the set bits of an effector mask. A bitflag enum cannot
	// enumerate its own values, so this stands in for that. It says nothing about which effectors a
	// given generator authors, which its channel accessor answers instead. Callers must not depend on
	// the order.
	ANIMGENOFFLINERUNTIME_API TConstArrayView<EAnimGenOfflineEffector> GetEffectorValues();

	// Stable identities for target channels. Display names and channel order may change independently.
	ANIMGENOFFLINERUNTIME_API FName GetFullBodyTargetChannelId();
	ANIMGENOFFLINERUNTIME_API FName GetEffectorTargetChannelId(EAnimGenOfflineEffector Effector);

	// Effector name expected by the generation model, or nullptr for None and combined masks. These
	// cross a process boundary as literals, so they must not be localized or renamed.
	ANIMGENOFFLINERUNTIME_API const TCHAR* GetEffectorModelName(EAnimGenOfflineEffector Effector);
}

// One target-pose keyframe: a full skeletal pose captured at a flagged frame, in UE world space.
// Bone order matches the owning FAnimGenOfflineTargetPoseData::BoneNames.
USTRUCT()
struct FAnimGenOfflineTargetPoseKeyframe
{
	GENERATED_BODY()

	// Source trigger-channel key tick. Stable identity used to match the key across edits.
	UPROPERTY()
	FFrameNumber KeyTick;

	// Frame index on the sampling grid, frame 0 = section start.
	UPROPERTY()
	int32 FrameIndex = 0;

	// Per-bone world positions in UE space (cm). Parallel to BoneRotations and the owner's BoneNames.
	UPROPERTY()
	TArray<FVector3f> BonePositions;

	// Per-bone world rotations in UE space. Parallel to BonePositions and the owner's BoneNames.
	UPROPERTY()
	TArray<FQuat4f> BoneRotations;

	// Actor world transform at capture time. When trajectory or timing edits move the character at this
	// key, the reconcile retargets the stored pose by the delta to the actor's current transform.
	UPROPERTY()
	FTransform ActorTransform = FTransform::Identity;

	// True once ActorTransform holds a sampled value. Data captured before this field existed adopts
	// the current actor transform on the next reconcile without shifting the pose.
	UPROPERTY()
	bool bHasActorTransform = false;

	// True when ActorTransform was sampled while generated root motion drove the actor. Such an anchor holds while
	// that motion is cleared, so the parked actor neither drags the pose along nor becomes a far-off pivot.
	UPROPERTY()
	bool bAnchorFromGeneratedMotion = false;

	// End effectors keyed at this frame, None when the frame only carries a full-body target pose.
	UPROPERTY()
	EAnimGenOfflineEffector Effectors = EAnimGenOfflineEffector::None;

	// True when the target-pose channel keyed this frame, so the captured pose constrains the whole
	// body. False for effector-only frames, where the pose is still captured because every effector at
	// a frame shares one capture, but only the effector joints constrain the result. Defaults true so
	// data captured before effectors existed loads as a plain full-body target.
	UPROPERTY()
	bool bIsFullBodyTarget = true;

	// Every channel key tick that snapped to this grid frame, including KeyTick. Lets the captured pose
	// survive deletion of whichever key currently owns KeyTick while others still flag the frame. Empty
	// on data captured before effectors existed, which reads as just KeyTick.
	UPROPERTY()
	TArray<FFrameNumber> SourceKeyTicks;
};

// One target-transform keyframe: the actor's world transform captured at a flagged frame, UE space.
USTRUCT()
struct FAnimGenOfflineTargetTransformKeyframe
{
	GENERATED_BODY()

	// Source trigger-channel key tick. Stable identity used to match the key across edits.
	UPROPERTY()
	FFrameNumber KeyTick;

	// Frame index on the sampling grid, frame 0 = section start.
	UPROPERTY()
	int32 FrameIndex = 0;

	// Actor world transform in UE space.
	UPROPERTY()
	FTransform Transform;
};

// Editor-only target-pose and target-transform data for one section, stored in UE world space. Shared
// across pose generators so each only converts to its model's frame when marshalling constraints.
USTRUCT()
struct FAnimGenOfflineTargetPoseData
{
	GENERATED_BODY()

	// Bone names shared by every pose keyframe (the sampled skeleton is identical for all keys).
	UPROPERTY()
	TArray<FName> BoneNames;

	// Captured skeletal poses, one per target-pose key, time-sorted.
	UPROPERTY()
	TArray<FAnimGenOfflineTargetPoseKeyframe> PoseKeyframes;

	// Captured actor transforms, one per target-transform key, time-sorted.
	UPROPERTY()
	TArray<FAnimGenOfflineTargetTransformKeyframe> TransformKeyframes;

	// Key ticks whose stored pose must be recaptured on the next reconcile, set when the user reposes
	// the character at that key. Other existing keys keep their captured pose across regenerations.
	UPROPERTY()
	TArray<FFrameNumber> PendingRecaptureTicks;

	void Reset()
	{
		BoneNames.Reset();
		PoseKeyframes.Reset();
		TransformKeyframes.Reset();
		PendingRecaptureTicks.Reset();
	}
};
