// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "AnimMixerBakeEvaluation.h"
#include "AnimMixerStandaloneEvaluation.h"
#include "EntitySystem/MovieSceneEntitySystem.h"
#include "UObject/ObjectKey.h"
#include "Animation/AnimCurveTypes.h"
#include "Animation/AttributesRuntime.h"
#include "UAFDataRegistryTypes.h"
#include "LODPose.h"
#include "MovieSceneMixedAnimationTarget.h"
#include "MovieSceneMixerBakeTargetSystem.generated.h"

struct FAnimNextEvaluationTask;

namespace UE::UAF
{
	struct FEvaluationVM;
}

// Hidden target struct used during bake evaluation to tell the target system
// to cache results instead of applying them. Never user-facing.
USTRUCT(meta=(Hidden))
struct FMovieSceneMixerBakeTarget : public FMovieSceneMixedAnimationTarget
{
	GENERATED_BODY()

	// Identifies the owning FBakeEvaluationScope. UPROPERTY so that
	// FMovieSceneAnimMixerKey (which hashes the target via reflection over
	// UPROPERTY fields) keys each scope to a distinct mixer entity.
	UPROPERTY()
	int32 ScopeID = 0;

	UE::MovieScene::AnimMixerBakeEvaluation::FBakeFilter Filter;
};

// Entity system that captures mixer evaluation results during bake evaluation.
// When bBakeActive is true, this system executes mixer programs in a temporary
// VM and stores results (root motion transform + keyframe) instead of applying
// them to any skeletal mesh.
UCLASS(MinimalAPI)
class UMovieSceneMixerBakeTargetSystem : public UMovieSceneEntitySystem
{
	GENERATED_BODY()

public:

	UMovieSceneMixerBakeTargetSystem(const FObjectInitializer& Init);

	// Result from a single bake evaluation frame. One per mixer entity that
	// matches FMovieSceneMixerBakeTarget during a flush. 
	struct FBakedResult
	{
		UE::UAF::FLODPoseHeap Pose;
		FBlendedHeapCurve Curves;
		UE::Anim::FHeapAttributeContainer Attributes;
		FTransform RootMotionTransform = FTransform::Identity;

		// Keeps the reference pose Pose points at alive. See FBakeResult::RefPoseHandle.
		UE::UAF::FDataHandle RefPoseHandle;

		bool IsValid() const { return Pose.IsValid(); }
	};

	// Accumulated baked results, populated during bake evaluation
	TArray<FBakedResult> BakedResults;

	// When true, the system captures results instead of being a no-op
	bool bBakeActive = false;

	// Time between bake samples, so stateful nodes advance the way they would during playback.
	float BakeDeltaTime = 0.0f;

	/**
	 * Returns the evaluator that runs the anim node tree for a given mesh.
	 *
	 * One per mesh and kept for the length of the bake, so that stepping frame by frame accumulates
	 * node state the same way playback would.
	 */
	MOVIESCENEANIMMIXER_API UE::MovieScene::FAnimMixerStandaloneEvaluator& GetNodeEvaluator(FObjectKey MeshKey);

	/** Drops the node trees held for the bake that just finished. */
	MOVIESCENEANIMMIXER_API void ResetNodeEvaluators();

private:

	virtual void OnSchedulePersistentTasks(UE::MovieScene::IEntitySystemScheduler* TaskScheduler) override;

	TMap<FObjectKey, TSharedPtr<UE::MovieScene::FAnimMixerStandaloneEvaluator>> NodeEvaluators;
};
