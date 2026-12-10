// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "KimodoSettings.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"
#include "KimodoPoseGeneratorEditor.generated.h"

#define UE_API KIMODO_API

class AActor;
class ISequencer;
class UKimodoPoseGenerator;
struct FAnimGenOfflineTargetPoseData;

// Editor class for UKimodoPoseGenerator, providing editor-specific functionality.
UCLASS(MinimalAPI)
class UKimodoPoseGeneratorEditor final : public UAnimGenOfflinePoseGeneratorEditor
{
	GENERATED_BODY()

public:
	// Factory function to create a new instance.
	UE_API static UKimodoPoseGeneratorEditor* MakeInstance(UObject* Outer);

	// Get the typed runtime pose generator.
	UE_API UKimodoPoseGenerator* GetKimodoPoseGenerator() const;

	//~ Begin UAnimGenOfflinePoseGeneratorEditor overrides.
	virtual bool SupportsAsyncGeneration() const override;
	virtual bool GatherInputs(UAnimGenOfflineGeneratorSection& Section,
	                          const FReferenceSkeleton& RefSkeleton,
	                          ISequencer& Sequencer,
	                          FAnimGenOfflineInferenceInput& OutInput,
	                          bool bCanReuseTrajectory) override;
	virtual void GetInferenceWorkerConfig(FString& OutWorkerScriptPath, TArray<FString>& OutExtraPythonPaths) const override;
	virtual int32 FinalizeFrameData(UAnimGenOfflineGeneratorSection& Section,
	                                const FReferenceSkeleton& RefSkeleton,
	                                const FAnimGenOfflineInferenceInput& Input,
	                                const FAnimGenOfflineInferenceOutput& Output,
	                                FAnimGenOfflineFrameData& OutFrameData) override;
	virtual void TickInference() override;
	virtual bool HandleGenerationError(const FAnimGenOfflineInferenceOutput& Output) override;
	virtual FText GetStatusText(int32 StatusCode) const override;
	virtual FText GetGenerationPhaseText(int32 StatusCode) const override;
	virtual UE::AnimGenOffline::EAnimGenOfflineGenerationStage GetGenerationStage(int32 StatusCode) const override;
	virtual FText GetStatusNotificationText(int32 StatusCode) const override;
	virtual bool ShouldShowStatusAsNotification(int32 StatusCode) const override;
	virtual FText GetLoadPhaseNotificationTitle() const override;
	virtual bool AddGenerationReportFacts(FJsonObject& OutFacts) const override;
	//~ End UAnimGenOfflinePoseGeneratorEditor overrides.

	// Adds what every worker request carries from the Kimodo settings: devices, encoder precision, cache folder, idle timeout and the
	// access setting, so a request that only loads the model or applies settings matches what a generation would ship.
	UE_API static void AddWorkerSettingsParams(const UKimodoSettings& Settings, FAnimGenOfflineInferenceInput& OutInput);

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FKimodoInvalidPoseConstraintTest;
#endif

	// Sample the trajectory into the buffers below. bCanReuseCache true allows returning the previous
	// samples when nothing that feeds them changed, skipping the per-frame sequencer scrub.
	bool UpdateTrajectory(ISequencer& Sequencer,
	                      const UAnimGenOfflineGeneratorSection& Section,
	                      FFrameRate TargetFrameRate,
	                      bool bCanReuseCache);

	// Sample the section-start animation frame to anchor generated movement without dense trajectory constraints.
	// bCanReuseCache follows the same cache policy as UpdateTrajectory.
	bool SampleActorInitialTransform(ISequencer& Sequencer,
	                                    const UAnimGenOfflineGeneratorSection& Section,
	                                    FFrameRate TargetFrameRate,
	                                    bool bCanReuseCache);

	// Convert reconciled world poses into TargetPose* buffers relative to InitialTransform's position without character scale.
	// Kimodo uses Y-up meters and world rotations in wxyz order.
	void SetTargetPoseConstraints(const FAnimGenOfflineTargetPoseData& Data, double WorldScale = 1.0);

	// Convert world transforms relative to StartTransform's position, using Y-up meters and world wxyz rotations.
	// StartTransform anchors frame zero, and WorldScale normalizes positions to the generation skeleton.
	void SetTargetTransformConstraints(const FAnimGenOfflineTargetPoseData& Data, const FTransform& StartTransform,
	                                   double WorldScale = 1.0);

	// Flatten the per-keyframe effector masks into the TargetEffector* buffers. The frame indices are a
	// subset of the target pose frames, so the model reuses the bone arrays those already carry.
	void SetEffectorTargetConstraints(const FAnimGenOfflineTargetPoseData& Data);

	// True when the trajectory buffers still hold the samples described by the cache key below, so a
	// gather whose edits were pose-only can skip the per-frame sequencer scrub entirely.
	bool IsTrajectoryCacheValid(const AActor* Actor,
	                            const UAnimGenOfflineGeneratorSection& Section,
	                            ISequencer& Sequencer,
	                            FFrameRate TargetFrameRate,
	                            bool bWithConstraintBuffers) const;

	// Record what the trajectory buffers were sampled from, called after a successful sample.
	void StampTrajectoryCache(const AActor* Actor,
	                          const UAnimGenOfflineGeneratorSection& Section,
	                          ISequencer& Sequencer,
	                          FFrameRate TargetFrameRate,
	                          bool bWithConstraintBuffers);

	// Positions as NumFrames * 3 xyz in Kimodo's Y-up meters, relative to the section start position.
	TArray<float> TrajectoryPositions;

	// Rotations as in (NumFrames * 4), where the 4 is wxyz (w first to match the model's convention).
	// In Kimodo's Y-up frame.
	TArray<float> TrajectoryOrientations;

	// Frame indices, relative to the section start at the trajectory frame rate (30 fps), where a
	// target pose was sampled. One entry per keyframe.
	TArray<int32> TargetPoseFrameIndices;

	// Bone names sampled at each target-pose keyframe. Same list of bones for every keyframe.
	TArray<FString> TargetPoseBoneNames;

	// Per-bone positions relative to the section start, in Kimodo's Y-up meters frame. Index as
	// ((KeyframeIndex * NumBones) + BoneIndex) * 3, NumKeyframes * NumBones * 3 floats total.
	TArray<float> TargetPosePositions;

	// Per-bone world-space rotations sampled at each flagged frame, in Kimodo's Y-up frame, wxyz.
	// Layout: TargetPoseFrameIndices.Num() * TargetPoseBoneNames.Num() * 4 (wxyz).
	TArray<float> TargetPoseRotations;

	// Parallel to TargetPoseFrameIndices: 1 when the frame is a whole-body target pose, 0 when it only
	// carries end effector targets. Every flagged frame ships a pose because the model's effector
	// constraints need the full joint array, so without this the model would constrain the whole body.
	TArray<int32> TargetPoseFullBodyFlags;

	// One entry per (frame, effector) pair. Frame indices are a subset of TargetPoseFrameIndices, so the
	// model reuses the pose already sent above instead of a second copy of the bone arrays.
	TArray<int32> TargetEffectorFrameIndices;

	// Effector names parallel to TargetEffectorFrameIndices, as the model names them.
	TArray<FString> TargetEffectorNames;

	// Frame indices (relative to section start, 30 fps) where a target actor transform was sampled.
	// One entry per Target Transform key. Populated only when the trajectory is off.
	TArray<int32> TargetTransformFrameIndices;

	// Animation frame positions relative to the section start at each Target Transform keyframe, in Kimodo's Y-up meters.
	// Layout NumKeys * 3 (xyz), same convention as TrajectoryPositions.
	TArray<float> TargetTransformPositions;

	// Sampled animation frame world rotations at each Target Transform keyframe, in Kimodo's Y-up frame, wxyz.
	// Layout NumKeys * 4. The model extracts yaw around Y to build the Root2D heading constraint.
	TArray<float> TargetTransformOrientations;

	// World transforms in UE coordinates, dense for Sequencer movement or a single section-start anchor for generated movement.
	TArray<FTransform> RootTrajectoryTransforms;

	// The section-start world transform anchors the generated origin and heading.
	FTransform InitialTransform = FTransform::Identity;

	// Cache key of the last successful trajectory sample. The mode flag separates UpdateTrajectory
	// (fills the model-facing constraint buffers) from SampleActorInitialTransform (clears them).
	TWeakObjectPtr<const UAnimGenOfflineGeneratorSection> TrajectoryCacheSection;
	TWeakObjectPtr<const AActor> TrajectoryCacheActor;
	FString TrajectoryCacheCharacterIdentity;
	TRange<FFrameNumber> TrajectoryCacheRange = TRange<FFrameNumber>::Empty();
	FFrameRate TrajectoryCacheFrameRate;
	bool bTrajectoryCacheWithConstraintBuffers = false;
	bool bTrajectoryCacheValid = false;

	// Cached exchange directory of our inference worker, where its motion-correction requests appear.
	// The request file paths are composed alongside it because TickInference runs every tick.
	FString WorkerExchangeDir;
	FString WorkerRequestManifestPath;
	FString WorkerRequestBlobPath;

	// Placements and encoder precision shipped with the last gathered request, since settings can change while
	// the async generation runs. GetStatusNotificationText describes the load phases from these.
	EKimodoModelPlacement SubmittedModelPlacement = EKimodoModelPlacement::Gpu;
	EKimodoTextEncoderPlacement SubmittedTextEncoderPlacement = EKimodoTextEncoderPlacement::Cpu;
	EKimodoTextEncoderPrecision SubmittedTextEncoderPrecision = EKimodoTextEncoderPrecision::Nf4;
};

#undef UE_API
