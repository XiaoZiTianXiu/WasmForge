// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Retargeter/IKRetargetProfile.h"

class UIKRetargeter;
class USkeletalMesh;
class UMetaHumanPerformance;
struct FFrameAnimationData;

class FMetaHumanBodyAnimRetargeter
{
public:
	bool Initialize(const USkeletalMesh* InSourceMesh, const USkeletalMesh* InTargetMesh, const UIKRetargeter* InRetargeter);

	bool IsInitialized() const { return Processor.IsInitialized(); }

	void RetargetFrame(const TMap<FString, FTransform>& InBodyAnimationData, TMap<FString, FTransform>& OutBodyAnimationData, float InDeltaTime);

private:

	FIKRetargetProcessor Processor;

	FRetargetProfile Profile;

	TStrongObjectPtr<const USkeletalMesh> SourceMesh = nullptr;
	TStrongObjectPtr<const USkeletalMesh> TargetMesh = nullptr;
};

/**
 * Retargets a performance's SMPL-FN body onto a target skeletal mesh in one step, with an IK retargeter whose
 * source is the SMPL-FN skeleton. The source mesh is the SMPL-FN body shaped to the performer, built on first use.
 * Outputs are local bone transforms of the target mesh, empty for frames without body animation.
 */
class FMetaHumanSMPLFNBodyRetargeter
{
public:
	bool Initialize(const USkeletalMesh* InTargetMesh, const UIKRetargeter* InRetargeter);

	/** One output per entry of the performance's animation data; false when no frame could be retargeted */
	bool RetargetAllFrames(const UMetaHumanPerformance* InPerformance, TArray<TMap<FString, FTransform>>& OutBoneTransforms);

	/** One frame, for frames that arrive one at a time while processing */
	void RetargetFrame(const FFrameAnimationData& InFrame, float InDeltaTime, TMap<FString, FTransform>& OutBoneTransforms);

private:

	bool SetSourceShape(const TArray<float>& InShape);

	TStrongObjectPtr<const USkeletalMesh> TargetMesh;
	TStrongObjectPtr<const UIKRetargeter> Retargeter;

	TOptional<TArray<float>> SourceShape;
	TStrongObjectPtr<USkeletalMesh> SourceMesh;
	FMetaHumanBodyAnimRetargeter BodyRetargeter;
};

/**
 * Chooses what a body Control Rig is keyed with on each frame, for frames visited in increasing order. A body Control
 * Rig is keyed on every frame with body or face animation, as it carries the head motion as well as the body: a frame
 * with face but no body holds the last body pose (the first one before any body frame), and a frame without a head
 * pose holds the last head pose.
 */
class FBodyControlRigKeySelector
{
public:
	/** InBodyBoneTransforms has one entry per entry of InAnimationData, or is null when the body was not retargeted */
	FBodyControlRigKeySelector(const TArray64<FFrameAnimationData>& InAnimationData, const TArray<TMap<FString, FTransform>>* InBodyBoneTransforms);

	/**
	 * Returns whether the frame is keyed. OutBodyBoneTransforms are the body transforms to key, null for none;
	 * OutHeadPoseFrameIndex is the frame whose head pose to key, INDEX_NONE when the frame has its own.
	 */
	bool Next(int32 InFrameIndex, const TMap<FString, FTransform>*& OutBodyBoneTransforms, int32& OutHeadPoseFrameIndex);

private:

	const TArray64<FFrameAnimationData>& AnimationData;
	const TArray<TMap<FString, FTransform>>* BodyBoneTransforms;
	const TMap<FString, FTransform>* HeldBodyBoneTransforms = nullptr;
	int32 LastHeadPoseFrameIndex = INDEX_NONE;
};
