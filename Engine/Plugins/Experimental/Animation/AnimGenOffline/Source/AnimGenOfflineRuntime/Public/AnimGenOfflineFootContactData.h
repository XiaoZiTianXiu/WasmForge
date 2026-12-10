// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/FrameRate.h"
#include "AnimGenOfflineFootContactData.generated.h"

#define UE_API ANIMGENOFFLINERUNTIME_API

// One planted-foot sample with its joint position and optional calibrated foot direction.
USTRUCT()
struct FAnimGenOfflineFootContact
{
	GENERATED_BODY()

	// Frame index (frame 0 = section start) where the point is planted.
	UPROPERTY()
	int32 Frame = 0;

	// World space position of the joint at that frame (UE space, cm).
	UPROPERTY()
	FVector WorldPosition = FVector::ZeroVector;

	// Calibrated sole direction in world space. Zero means no reliable orientation was captured.
	UPROPERTY()
	FVector WorldForward = FVector::ZeroVector;
};

// One named foot contact point (for example the "ball_l" bone) with its planted samples.
USTRUCT()
struct FAnimGenOfflineFootContactPoint
{
	GENERATED_BODY()

	// Bone/joint name of this contact point, for example "ball_l" or "heel_r".
	UPROPERTY()
	FName Name;

	// Planted samples, sorted by frame. Only planted frames are stored, each with its position.
	UPROPERTY()
	TArray<FAnimGenOfflineFootContact> Contacts;
};

// Pairs a rear contact carrying the calibrated direction with a front contact defining the marker span.
USTRUCT()
struct FAnimGenOfflineFootContactPair
{
	GENERATED_BODY()

	// Index into the contact points of the rear joint, for example the ankle.
	UPROPERTY()
	int32 RearPointIndex = INDEX_NONE;

	// Index into the contact points of the front joint, for example the ball or toe.
	UPROPERTY()
	int32 FrontPointIndex = INDEX_NONE;
};

// Foot contact debug data of a generation: N named contact points sampled at a fixed frame rate.
// Pose generators store this to drive the viewport foot contact visualization.
USTRUCT()
struct FAnimGenOfflineFootContactDebugData
{
	GENERATED_BODY()

	UE_API void Reset();

	// True when there is at least one contact point and the world positions have been captured.
	UE_API bool IsValid() const;

	UE_API int32 GetNumFrames() const;
	UE_API FFrameRate GetFrameRate() const;
	UE_API int32 GetNumContactPoints() const;
	UE_API const FAnimGenOfflineFootContactPoint& GetContactPoint(int32 PointIndex) const;

	// Foot pairs, each grouping a rear and front contact point. Empty when the generator supplies
	// unpaired points, in which case the viewport falls back to drawing a single marker per point.
	UE_API int32 GetNumFootPairs() const;
	UE_API const FAnimGenOfflineFootContactPair& GetFootPair(int32 PairIndex) const;

	// Pair two contact points into one foot. Indices must be valid, distinct points. Logs and ignores
	// the pair otherwise. Call after the points have been built.
	UE_API void AddFootPair(int32 RearPointIndex, int32 FrontPointIndex);

	// True when the given contact point is planted at the given frame.
	UE_API bool IsInContact(int32 PointIndex, int32 FrameIndex) const;

	// Find a contact point's world position at an exact frame. False when the point is not planted
	// there. Used to look up a paired joint's position at the same frame.
	UE_API bool TryGetContactPosition(int32 PointIndex, int32 FrameIndex, FVector& OutPosition) const;

	// Build contact points from dense frame-major flags (Python bridge), laid out as
	// Flags[Frame*NumPoints + Point]. Positions stay zero, fill via SetWorldPositions. False on size mismatch.
	UE_API bool InitFromDenseFlags(int32 InNumFrames,
	                               FFrameRate InFrameRate,
	                               const TArray<FString>& PointNames,
	                               const TArray<bool>& Flags);

	// Build named contact points with no planted frames yet. The caller derives them via
	// DetectContactsFromVelocity. Returns false on invalid frame count, point count or frame rate.
	UE_API bool InitEmptyPoints(int32 InNumFrames,
	                            FFrameRate InFrameRate,
	                            const TArray<FString>& PointNames);

	// Detect a point's planted frames from dense per-frame positions: planted when speed < VelocitySpeedThreshold
	// and height (axis UpAxisIndex) < HeightThreshold. MedianFilterSize denoises. False on size mismatch.
	UE_API bool DetectContactsFromVelocity(int32 PointIndex,
	                                       const TArray<FVector>& DenseWorldPositions,
	                                       float VelocitySpeedThreshold,
	                                       float HeightThreshold,
	                                       int32 UpAxisIndex,
	                                       int32 MedianFilterSize);

	// Capture a point's world positions from a dense per-frame array at each planted frame.
	// DenseWorldPositions must hold one entry per frame. False on size mismatch or invalid point index.
	UE_API bool SetWorldPositions(int32 PointIndex, const TArray<FVector>& DenseWorldPositions);

	// Clear calibration when replacing the animation or character mesh.
	UE_API void ResetWorldDirections();

	// Capture a dense world direction at each planted frame. Zero directions request an unoriented marker.
	UE_API bool SetWorldDirections(int32 PointIndex, const TArray<FVector>& DenseWorldDirections);

	// Capture every contact point's world positions from frame-major bone world matrices, sized
	// InNumFrames * NumBones and indexed [FrameIndex * NumBones + BoneIndex] (FAnimGenOfflineBoneMath
	// layout). Contact point names must match entries in BoneNames. Resets the data and returns
	// false when a name is missing or the frame counts disagree.
	UE_API bool CaptureWorldPositionsFromMatrices(int32 InNumFrames,
	                                              int32 NumBones,
	                                              const TArray<FName>& BoneNames,
	                                              const TArray<FMatrix>& WorldMatrices);

	// Apply a transform to stored positions and directions, such as the trajectory's initial transform.
	UE_API void TransformPositions(const FTransform& Transform);

private:
	// The named contact points and their sparse planted samples.
	UPROPERTY()
	TArray<FAnimGenOfflineFootContactPoint> ContactPoints;

	// Optional grouping of contact points into feet (rear + front joint) for oriented drawing.
	UPROPERTY()
	TArray<FAnimGenOfflineFootContactPair> FootPairs;

	// Number of frames the generation covers, used to validate dense position input.
	UPROPERTY()
	int32 NumFrames = 0;

	// The frame rate the contact frames are sampled at, used to map the playhead to a frame.
	UPROPERTY()
	FFrameRate FrameRate;

	// True once the world positions have been captured for the contact samples. Distinguishes the
	// intermediate state (frames known, positions not yet supplied) from drawable data.
	UPROPERTY()
	bool bWorldPositionsCaptured = false;
};

#undef UE_API
