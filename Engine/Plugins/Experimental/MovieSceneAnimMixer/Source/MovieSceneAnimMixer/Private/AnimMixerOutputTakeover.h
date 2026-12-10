// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimMixerComponentTypes.h"
#include "AnimMixerStandaloneEvaluation.h"
#include "CoreTypes.h"
#include "Engine/EngineBaseTypes.h"
#include "Graph/UAFSystemOutputFilter.h"
#include "Module/UAFModuleInstanceComponent.h"
#include "UObject/ObjectPtr.h"

#include "AnimMixerOutputTakeover.generated.h"

class USkeletalMeshComponent;

/**
 * Runs the mixer over the pose a UAF system writes, for an actor whose graph has no Sequencer layer.
 *
 * Dragging such an actor into a sequence has to animate it, and nothing in its graph knows the mixer
 * exists. Rather than requiring the graph be authored for it, this installs itself where every pose
 * the system writes passes through, and replaces that pose with the mixer's result layered over it.
 *
 * The result is the same evaluation the bake and the anim instance takeover run, so this is another
 * caller of that path rather than a fifth way of evaluating a tree. What it does not give is any
 * interplay inside the graph, which is what authoring a layer buys instead.
 */
USTRUCT()
struct FMovieSceneMixerOutputTakeoverComponent : public FUAFModuleInstanceComponent
#if CPP
	, public UE::UAF::ISystemOutputFilter
#endif
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual ~FMovieSceneMixerOutputTakeoverComponent() override;

	/**
	 * Publishes the tree to run over the system's output, and the mesh it is evaluated against.
	 *
	 * Called from inside the module's own task, so the tree is swapped where nothing is reading it.
	 * A null tree takes the filter back off, leaving the system's own pose alone.
	 */
	MOVIESCENEANIMMIXER_API void SetMixerTree(
		const UE::MovieScene::FAnimMixerNodeDescPtr& InNodeDesc,
		USkeletalMeshComponent* InMeshComponent,
		ETickingGroup InTakeoverTickGroup);

	//~ Begin ISystemOutputFilter interface
	MOVIESCENEANIMMIXER_API virtual void FilterSystemOutput(
		const UE::UAF::FModuleTaskContext& InContext,
		FAnimNextGraphLODPose& InOutPose,
		const FAnimNextGraphReferencePose& InRefPose,
		int32 InLOD,
		TOptional<ETickingGroup> InTickGroup) override;
	//~ End ISystemOutputFilter interface

private:

	//~ Begin FUAFModuleInstanceComponent interface
	MOVIESCENEANIMMIXER_API virtual void OnBeginExecution(float InDeltaTime) override;
	//~ End FUAFModuleInstanceComponent interface

	/** The tree this runs. Replaced whenever the mixer publishes a new one. */
	UE::MovieScene::FAnimMixerNodeDescPtr HostedTree;

	/** The mesh the tree is evaluated against, which the evaluator needs for the reference pose. */
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> MeshComponent;

	/** Holds the node instances between writes, so what they accumulate survives. */
	UE::MovieScene::FAnimMixerStandaloneEvaluator Evaluator;

	/** The module's delta for this execution, which is what advances the tree. */
	float DeltaTime = 0.0f;

	/**
	 * The phase this takes over.
	 *
	 * A system writes a pose in every phase it runs in, and replacing all of them would put the sequence
	 * over the physics and movement corrections that are meant to land on top of it. Taking over one
	 * phase leaves the later ones to write over the result, which is what an author expects.
	 */
	ETickingGroup TakeoverTickGroup = TG_PrePhysics;

	/** This component's installed filter, valid while it is installed, so it removes only its own. */
	UE::UAF::FSystemOutputFilterHandle FilterHandle;
};
