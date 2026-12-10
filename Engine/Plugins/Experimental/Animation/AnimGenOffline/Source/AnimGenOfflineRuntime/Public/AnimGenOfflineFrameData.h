// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Math/Transform.h"
#include "Misc/FrameRate.h"
#include "AnimGenOfflineFrameData.generated.h"

#define UE_API ANIMGENOFFLINERUNTIME_API

struct FReferenceSkeleton;
class USkeletalMesh;
class UAnimSequence;

USTRUCT(MinimalAPI)
struct UE_API FAnimGenOfflineFrameData
{
	GENERATED_BODY()

	FAnimGenOfflineFrameData();
	FAnimGenOfflineFrameData(int32 InNumFrames, const TArray<FName>& InBones, FFrameRate InFrameRate);

	// Defaulted so newly added members can never be silently dropped from copies or moves.
	FAnimGenOfflineFrameData(const FAnimGenOfflineFrameData& Other) = default;
	FAnimGenOfflineFrameData(FAnimGenOfflineFrameData&& Other) = default;
	~FAnimGenOfflineFrameData() = default;

	FAnimGenOfflineFrameData& operator=(const FAnimGenOfflineFrameData& Other) = default;
	FAnimGenOfflineFrameData& operator=(FAnimGenOfflineFrameData&& Other) = default;

	const TArray<FName>& GetBoneNames() const;
	FName GetBoneName(int32 BoneIndex) const;
	const FFrameRate& GetFrameRate() const;
	int32 GetNumBones() const;
	int32 GetNumFrames() const;
	bool IsValid() const;

	/** Identifies the character configuration used to generate this data, including stored variations. */
	UPROPERTY()
	FString CharacterIdentity;

	// Get the root bone index. This searches for the bone named "root". If that doesn't exist it assumes bone index 0 is the root.
	// A requirement is that IsValid() must return true.
	int32 FindRootBoneIndex() const;

	TArrayView<FTransform> GetTransformsForFrame(int32 FrameIndex);
	TConstArrayView<FTransform> GetTransformsForFrame(int32 FrameIndex) const;
	const FTransform& GetTransformForBone(int32 FrameIndex, int32 BoneIndex) const;
	void SetBoneTransform(int32 FrameIndex, int32 BoneIndex, const FTransform& BoneTransform);
	const TArray<FTransform>& GetTrajectoryTransforms() const;

	// Set the trajectory transforms. The input array size must be equal to the number of frames.
	void SetTrajectoryTransforms(const TArray<FTransform>& InTransforms);

	// Whether the trajectory transforms hold the generated root motion and should be keyed onto the
	// actor's transform track. Set by generators that derive the trajectory from their own output.
	void SetTrajectoryDrivesActor(bool bInTrajectoryDrivesActor);
	bool ShouldTrajectoryDriveActor() const;

	// Remove all root node transforms. Root will be set to identity. Nothing else will be modified.
	void ZeroRootTransforms();

	// Translate the animation so the first frame starts at 0,0,0.
	// The rotation and scale are untouched. It only modifies the translation, so keeps the same facing direction.
	void TransformToStartAtOrigin();

	// Transform the root frames by a constant transform. Only the root bone is modified, for all frames.
	// Post multiplication: NewRootTransform = CurrentRootTransform * Transform.
	void TransformRootFrames(const FTransform& Transform);

	// Transform the root frames by a per frame transform. Only the root bone is modified. InTransforms
	// must have GetNumFrames() entries. Post multiplication: NewRoot = CurrentRoot * InTransforms[FrameIndex].
	void TransformRootFrames(const TArray<FTransform>& InTransforms);

	// Make the root transforms relative to the provided trajectory that you have set with SetTrajectoryTransforms.
	// If those haven't been set, nothing will be done.
	void MakeRootFramesRelativeToTrajectory();

	// Convert the current frame data to a UAnimSequence, overwriting any existing contents of OutAnimSequence.
	// SkeletalMesh is used as the preview mesh and its skeleton becomes the sequence's skeleton.
#if WITH_EDITOR
	void ToAnimSequence(USkeletalMesh* SkeletalMesh, UAnimSequence& OutAnimSequence, bool bLastFrameIsClosingKey = false) const;

	// Initialize this frame data from an animation sequence, sampling local space bone transforms at
	// SampleRate. Poses are interpolated when SampleRate differs from the source frame rate.
	void InitFromAnimSequence(const UAnimSequence* Sequence, FFrameRate SampleRate);
#endif

private:
	// The transforms for all frames, for all bones.
	UPROPERTY()
	TArray<FTransform> Transforms;

	// The desired root trajectory, stored separately from the root bone transforms.
	UPROPERTY()
	TArray<FTransform> TrajectoryTransforms;

	// See SetTrajectoryDrivesActor. Serialized so variation switches and later bakes keep keying the actor.
	UPROPERTY()
	bool bTrajectoryDrivesActor = false;

	// The bone names. Parent node names come before their children.
	UPROPERTY()
	TArray<FName> BoneNames;

	// The number of frames we store data for.
	UPROPERTY()
	int32 NumFrames = 0;

	// The frame rate of the data.
	UPROPERTY()
	FFrameRate FrameRate;
};

#undef UE_API
