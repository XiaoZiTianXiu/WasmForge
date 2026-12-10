// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimMixerComponentTypes.h"
#include "CoreTypes.h"
#include "Graph/AnimNext_LODPose.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"

class USkeletalMeshComponent;
struct FAnimNextGraphLODPose;
struct FPoseContext;

namespace UE::MovieScene
{

struct FMovieSceneMixerBasePoseNode;

/** What one standalone evaluation needs to know. */
struct FAnimMixerStandaloneEvaluateArgs
{
	/** The mixer tree to run. */
	FAnimMixerNodeDescPtr NodeDesc;

	/** The mesh the tree is evaluated against. */
	USkeletalMeshComponent* MeshComponent = nullptr;

	/** Advances the stateful nodes beneath the tree. */
	float DeltaTime = 0.0f;

	/**
	 * The LOD to build the result at. INDEX_NONE takes the mesh's predicted LOD.
	 *
	 * A caller supplying an incoming pose has already sized it, and the two can disagree while a LOD
	 * transition is in flight, which would blend poses built for different bone counts.
	 */
	int32 LODLevel = INDEX_NONE;

	/**
	 * The pose the mixer layers over, for a host that has already evaluated its own animation.
	 * Must stay alive for the duration of the call. Null layers over the reference pose.
	 */
	const FAnimNextGraphLODPose* IncomingPose = nullptr;

	/** Whether the caller is asking for an additive result. */
	bool bAdditive = false;
};

/**
 * Runs a mixer node description outside any host graph, for the targets that own their evaluation.
 *
 * Holds the node instances between calls, because a node that is rebuilt loses the state it
 * accumulated: a motion match already resolved, a dead blend part way through, a mirroring cache.
 *
 * The mixer publishes a fresh tree every evaluation. This reconciles each one into a copy it owns,
 * on whichever thread it is evaluated from, so the nodes keep their state and no other thread ever
 * writes the descriptions they read.
 */
class FAnimMixerStandaloneEvaluator
{
public:

	/**
	 * Updates and evaluates the given tree, filling OutPose.
	 *
	 * Reuses the node tree when handed a description of the same shape as last time, and rebuilds it
	 * otherwise. Returns false when nothing could be evaluated.
	 */
	MOVIESCENEANIMMIXER_API bool Evaluate(
		const FAnimMixerStandaloneEvaluateArgs& Args,
		FAnimNextGraphLODPose& OutPose);

	MOVIESCENEANIMMIXER_API ~FAnimMixerStandaloneEvaluator();

	/** Drops the node tree, so the next evaluation starts from a clean state. */
	MOVIESCENEANIMMIXER_API void Reset();

	/** The tree currently held, for asking what survived a rebuild. Null before the first evaluation. */
	const UE::UAF::FUAFAnimNodePtr& GetRootNode() const
	{
		return RootNode;
	}

private:

	UE::UAF::FUAFAnimNodeReferenceCollector GCReferences;
	UE::UAF::FUAFAnimNodePtr RootNode;

	/** This evaluator's own copy of the description, which is what RootNode reads. */
	FAnimMixerNodeDescPtr HostedTree;

	/** The description handed in last, so one handed in again unchanged is not reconciled twice. */
	FAnimMixerNodeDescPtr LastAdopted;

	/** Where the incoming pose is handed to the tree. Found once per build, owned by RootNode. */
	FMovieSceneMixerBasePoseNode* BasePoseNode = nullptr;
};

/**
 * Runs a mixer tree over an anim graph's output, layering it over the pose already in Output.
 *
 * Handles the conversion in both directions. Leaves Output untouched and returns false when the tree
 * could not be evaluated, so a caller can fall back to what it already had.
 */
MOVIESCENEANIMMIXER_API bool EvaluateMixerOverPoseContext(
	FAnimMixerStandaloneEvaluator& Evaluator,
	const FAnimMixerNodeDescPtr& NodeDesc,
	USkeletalMeshComponent* MeshComponent,
	int32 LODLevel,
	float DeltaTime,
	FPoseContext& Output);

} // namespace UE::MovieScene
