// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::UAF::Editor
{

/** One sample of a root motion trajectory, we pass this to abstract away assets. */
struct FUAFTrajectoryPreviewSample
{
	/** Local-to-cycle delta transform. */
	FTransform DeltaTransform;

	/** Absolute component-space root bone orientation at this sample. */
	FQuat RootBoneRotation;
};

/** Mode describing how a timeline preview accumulates root motion across loops. */
enum class EUAFRootMotionPreviewMode : uint8
{
	/** Don't apply root motion at all. */
	Ignore,

	/** Continuously accumulate. Capsule keeps moving across loops. */
	Loop,

	/** Apply within a cycle, but reset to origin at each loop boundary. */
	LoopAndReset,
};

/**
 * Experimental. May be removed / relocated whenever we switch to the future generic content
 * browser IAssetPreviewCustomization API.
 *
 * Optional interface for asset previews that want to support root motion related extensions.
 * Provides endpoints used for visualizing and applying root motion.
 */
class IUAFRootMotionPreviewProvider
{
public:

	virtual ~IUAFRootMotionPreviewProvider() = default;

	/** Out-param fill of trajectory samples. */
	virtual void GetTrajectorySamples(TArray<FUAFTrajectoryPreviewSample>& OutSamples) const { }

	/** 
	 * Transform representing the actor transform at the beginning of this preview. 
	 * For EUAFRootMotionPreviewMode::Loop, this value should have all previously applied root motion accumulated.
	 */
	virtual FTransform GetRootMotionReferenceTransform() const { return FTransform::Identity; }

	/** Current world-space root capsule location. */
	virtual FVector GetCurrentRootLocation() const { return FVector::ZeroVector; }

	/** True if the current asset has root motion data to preview. */
	virtual bool DoesCurrentAssetHaveRootMotion() const { return false; }

	/** Apply this frame's accumulated root motion. */
	virtual void ConsumeRootMotion() {}

	/** Reset the previewed capsule's root transform to identity (e.g. on root-motion-mode toggle). */
	virtual void ResetPreviewTransform() {}

	/** Switch the root-motion preview mode. */
	virtual void SetRootMotionMode(EUAFRootMotionPreviewMode Mode) {}
};

} // namespace UE::UAF::Editor
