// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "MovieSceneSection.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "EntitySystem/IMovieSceneEntityProvider.h"
#include "StructUtils/InstancedStruct.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "Animation/AnimationAsset.h"
#include "EvaluationVM/EvaluationTask.h"
#include "AnimMixerComponentTypes.h"
#include "AnimSequencerInstanceProxy.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "MovieSceneStitchAnimSection.generated.h"

class UAnimSequence;
class UPoseSearchDatabase;

namespace UE::PoseSearch
{
	struct IPoseHistory;
}

struct FUAFAssetInstance;

USTRUCT()
struct FMovieSceneStitchAnimComponentData
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UObject> StitchDatabase;

	UPROPERTY()
	TObjectPtr<UAnimationAsset> TargetPoseAsset;
	
	UPROPERTY()
	float TargetAnimationTimeSeconds = 0.0f;

	UPROPERTY()
	FTransform TargetTransform;

	UPROPERTY()
	FFrameNumber StartFrame;

	UPROPERTY()
	FFrameNumber EndFrame;

	UPROPERTY()
	EMovieSceneRootMotionSpace TargetTransformSpace = EMovieSceneRootMotionSpace::AnimationSpace;

	UPROPERTY()
	bool bAuthoritativeRootMotion = true;
	
	UPROPERTY()
	FName OverridePoseHistoryTag;

	double MapTimeToSectionSeconds(FFrameTime InPosition, FFrameRate InFrameRate) const;
};

/** What a stitch section resolves to for one evaluation, once its motion match has settled. */
struct FMovieSceneStitchAnimSample
{
	UAnimSequence* Sequence = nullptr;
	float AnimationTime = 0.0f;
	float PreviousAnimationTime = 0.0f;

	/** Where the warp wants the mesh, in the space the root bone is authored in. */
	FTransform RootTransform = FTransform::Identity;

	bool bIsAuthoritativeRootMotion = false;
};

USTRUCT()
struct FMovieSceneStitchAnimEvaluationTask : public FAnimNextEvaluationTask
{
	GENERATED_BODY()

	DECLARE_ANIM_EVALUATION_TASK(FMovieSceneStitchAnimEvaluationTask)

	// Task entry point
	MOVIESCENEPOSESEARCHTRACKS_API virtual void Execute(UE::UAF::FEvaluationVM& VM) const override;

	// Locates the pose history the motion match searches against, from the bound anim instance
	MOVIESCENEPOSESEARCHTRACKS_API const UE::PoseSearch::IPoseHistory* FindPoseHistory() const;

	/**
	 * As FindPoseHistory, but also reaching a pose history published as a UAF variable.
	 *
	 * A UAF host has no anim instance to tag, so its pose history node publishes itself into a
	 * variable instead. OverridePoseHistoryTag names it in both worlds: as the tag on an anim
	 * blueprint's collector node, and as the variable name in a UAF system.
	 */
	MOVIESCENEPOSESEARCHTRACKS_API const UE::PoseSearch::IPoseHistory* FindPoseHistory(
		FUAFAssetInstance* VariablesOwner) const;

	// Runs the motion match, unless it has already settled on an animation
	MOVIESCENEPOSESEARCHTRACKS_API void ResolveMatchedAsset(const UE::PoseSearch::IPoseHistory* PoseHistory) const;

	// Works out what to sample and where to place the root this evaluation. Returns false until the
	// motion match has produced an animation sequence to play.
	MOVIESCENEPOSESEARCHTRACKS_API bool ResolveSample(FMovieSceneStitchAnimSample& OutSample) const;

	UPROPERTY(Transient)
	FMovieSceneStitchAnimComponentData StitchData;

	// Initial sequencer time when the motion matching calculation was done
	UPROPERTY(Transient)
	float InitialTime = -1.f;

	// Time until our target pose
	UPROPERTY(Transient)
	float TimeToTarget = -1.f;

	// Previous sequencer time
	UPROPERTY(Transient)
	float PreviousTime = -1.f;

	// Current sequencer time
	UPROPERTY(Transient)
	float CurrentTime = -1.f;

	UPROPERTY(Transient)
	FTransform InitialRootTransform = FTransform::Identity;

	UPROPERTY(Transient)
	TWeakObjectPtr<const UObject> ContextObject;

	UPROPERTY(Transient)
	FTransform SequenceTransformOrigin = FTransform::Identity;

	// Calculated and cached by the motion match at InitialTime
	UPROPERTY(Transient)
	mutable TObjectPtr<UAnimationAsset> MatchedAsset;

	UPROPERTY(Transient)
	mutable float MatchedAssetTime = 0.f;

	UPROPERTY(Transient)
	FTransform MeshToActorTransform = FTransform::Identity;

	UPROPERTY(Transient)
	mutable float MatchedAssetActualIntervalTime = 0.f;
};



/**
 * A stitch contribution on the anim node backend.
 *
 * Carries the task rather than a resolved animation. The motion match reads a pose history, which
 * only exists inside a graph update, so the node runs the search when it first updates and plays the
 * result from there. Description build has no graph to read one from.
 */
USTRUCT()
struct FMovieSceneStitchAnimNodeDesc : public UE::UAF::FUAFModifierAnimNodeDesc
{
	GENERATED_BODY()

	/** Holds the search inputs and caches its result, and outlives the node reading it. */
	TSharedPtr<const FMovieSceneStitchAnimEvaluationTask> AnimTask;

	MOVIESCENEPOSESEARCHTRACKS_API virtual UE::UAF::FUAFAnimNodePtr CreateInstance(
		UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
};

namespace UE::MovieScene
{
	/**
	 * Builds the node description a stitch section contributes to the anim op backend.
	 *
	 * Shared with the system that publishes it every evaluation, so a test can ask for the same
	 * description the sequence would without standing up an entity manager to get at it.
	 */
	MOVIESCENEPOSESEARCHTRACKS_API void BuildStitchNodeDesc(
		const TSharedPtr<FMovieSceneStitchAnimEvaluationTask>& AnimTask,
		FAnimMixerNodeDescPtr& OutNodeDesc);
}

/**
 * Handles generating and playing back transitional skeletal animations from a stitch database.
 */
UCLASS( MinimalAPI, DisplayName="Animation Stitch")
class UMovieSceneStitchAnimSection
	: public UMovieSceneSection
	, public IMovieSceneEntityProvider
	, public IMovieSceneAnimationMixerItemInterface
{
	GENERATED_BODY()

public:

	UMovieSceneStitchAnimSection(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(EditAnywhere, Category = "Stitch", meta=(AllowedClasses = "/Script/PoseSearch.PoseSearchDatabase"))
	TObjectPtr<UObject> StitchDatabase;

	UPROPERTY(EditAnywhere, Category = "Stitch")
	TObjectPtr<UAnimationAsset> TargetPoseAsset;

	// TODO: Is this the best way to specify this?
	UPROPERTY(EditAnywhere, Category = "Stitch")
	float TargetAnimationTimeSeconds = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Stitch")
	FTransform TargetTransform;

	/** The weight curve for this animation section */
	UPROPERTY()
	FMovieSceneFloatChannel Weight;

	UPROPERTY(EditAnywhere, Category = "Stitch")
	EMovieSceneRootMotionSpace TargetTransformSpace = EMovieSceneRootMotionSpace::AnimationSpace;

	UPROPERTY(EditAnywhere, Category = "Stitch")
	bool bAuthoritativeRootMotion = true;

	// When using animation blueprints, can be used to search for a specific pose history node by tag.
	// This allow you to have a pose history node pre-sequencer for blending into sequences,
	// but still capture a separate pose history afterwards for blending out.
	UPROPERTY(EditAnywhere, category = "Stitch")
	FName OverridePoseHistoryTag;

	//~ UMovieSceneSection interface
	virtual EMovieSceneChannelProxyType CacheChannelProxy() override;
	virtual UObject* GetSourceObject() const override;

	virtual FColor GetMixerItemTint() const override
	{
		return MixerTintOverride;
	}

protected:

	virtual float GetTotalWeightValue(FFrameTime InTime) const override;

	/** ~IMovieSceneEntityProvider interface */
	virtual void ImportEntityImpl(UMovieSceneEntitySystemLinker* EntityLinker, const FEntityImportParams& InParams, FImportedEntity* OutImportedEntity) override;

	FColor MixerTintOverride = FColor(20, 70, 120, 200);

};

namespace UE::MovieScene
{
	/**
	 * Adds a world-space Root Motion Settings decoration to Section. Stitch sections always produce world-space root
	 * motion through motion matching, so an animation mixer needs this to apply the right space compensation.
	 */
	MOVIESCENEPOSESEARCHTRACKS_API void AddDefaultStitchRootMotionDecoration(UMovieSceneStitchAnimSection& Section);

	/** How long a Stitch section added to an animation mixer layer lasts, until its range is changed. */
	inline constexpr double MixerStitchSectionDurationSeconds = 3.0;

	/**
	 * Creates a Stitch section for an animation mixer track, set up as the mixer layer's Stitch Animation menu sets it
	 * up: it stitches from Database, starts at StartFrame, lasts MixerStitchSectionDurationSeconds and has the default
	 * root motion decoration. The caller places it on a row and adds it to Track.
	 */
	MOVIESCENEPOSESEARCHTRACKS_API UMovieSceneStitchAnimSection* MakeMixerStitchSection(UMovieSceneTrack& Track, UPoseSearchDatabase& Database, FFrameNumber StartFrame);
}
