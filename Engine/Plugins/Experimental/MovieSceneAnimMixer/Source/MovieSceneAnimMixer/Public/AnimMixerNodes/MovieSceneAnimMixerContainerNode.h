// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "EntitySystem/MovieSceneSequenceInstanceHandle.h"
#include "CoreTypes.h"
#include "BindableValue/UAFBindableTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFScopedTypeId.h"
#include "UObject/ObjectKey.h"

#include "MovieSceneAnimMixerContainerNode.generated.h"

/** One contribution to a container, and the section it came from. */
USTRUCT()
struct FMovieSceneAnimMixerContainerSlot
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API FMovieSceneAnimMixerContainerSlot();

	UPROPERTY()
	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;

	/**
	 * The section this contribution belongs to, which together with Instance is what a node is matched
	 * against once the arrangement around it has changed.
	 *
	 * Unset for a contribution that is not a section, such as the pose the mixer layers over.
	 */
	FObjectKey Section;

	/**
	 * Which playing instance of the sequence this contribution came from; the section alone does not
	 * identify one, since the same section can be reached through different instances.
	 */
	UE::MovieScene::FInstanceHandle Instance;

	/**
	 * Identifies the description this slot holds, for as long as it is the same one.
	 *
	 * Fresh for every slot that is built, and carried across when a reconcile keeps a slot's
	 * description in place. A node compares this rather than the description's address: a description
	 * can be released and another allocated at the same address between two updates of the node, and
	 * the address alone would then say nothing had changed.
	 */
	uint64 Serial = 0;
};

/**
 * An ordered run of contributions that blend onto one another.
 *
 * Each contribution carries the operation that combines it with what is beneath, so this evaluates
 * its children in order and contributes no operation of its own. Children are matched to the
 * description by section rather than by position, so a section that is still playing keeps the node
 * it had when others start or stop around it.
 */
USTRUCT(meta=(Hidden))
struct FMovieSceneAnimMixerContainerDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FMovieSceneAnimMixerContainerSlot> Slots;

	/**
	 * The sequence's resolved delta for this run, in seconds, which the contributions beneath advance on
	 * in place of the graph's own. Zero wherever the playhead is not moving, so that anything timed
	 * within the run stands still with it rather than running on into real time.
	 */
	UPROPERTY()
	FBindableFloat SequenceDeltaTime = 0.0f;

	//~ Begin FUAFAnimNodeDesc interface
	MOVIESCENEANIMMIXER_API virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
	//~ End FUAFAnimNodeDesc interface
};

namespace UE::MovieScene
{

/**
 * The clock the graph was advancing on before a container put the sequence's in effect.
 *
 * Offered to the contributions beneath so that one which has to stay on real time can find it. A rig
 * simulating physics is the case that needs this: it carries on running while the playhead is still,
 * and playing a sequence at rate is not meant to make the simulation run at rate with it.
 */
struct FMovieSceneMixerGraphClock
{
	static constexpr UE::UAF::FUAFScopedTypeId TypeId =
		UE::UAF::FUAFScopedTypeId::MakeFromString(TEXT("FMovieSceneMixerGraphClock"));

	/**
	 * The graph's delta before any play rate, which is the form PushDeltaTime takes.
	 *
	 * PushDeltaTime applies the play rate itself, so handing it the scaled delta would apply the rate
	 * twice.
	 */
	float UpdateDeltaTime = 0.0f;

	/** The graph's delta with the play rate applied, for anything advancing on real time directly. */
	float DeltaTime = 0.0f;
};

/** Evaluates a container's contributions in order, keeping the nodes of the sections that remain. */
class FMovieSceneAnimMixerContainerNode : public UE::UAF::FUAFAnimNode
{
public:

	typedef FMovieSceneAnimMixerContainerDesc DescType;

	MOVIESCENEANIMMIXER_API explicit FMovieSceneAnimMixerContainerNode(
		UE::UAF::FUAFAnimGraphUpdateContext& Context,
		const FMovieSceneAnimMixerContainerDesc& InDesc);

#if UAF_TRACE_ENABLED
	MOVIESCENEANIMMIXER_API virtual FString GetDebugName() const override;
	MOVIESCENEANIMMIXER_API virtual UStruct* GetDebugStruct() const override;
#endif

protected:

	//~ Begin FUAFAnimNode interface
	MOVIESCENEANIMMIXER_API virtual void PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context) override;
	MOVIESCENEANIMMIXER_API virtual void PostUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context) override;
#if DO_CHECK
	MOVIESCENEANIMMIXER_API virtual uint32 ValidateAnimOps(uint32 NumAnimOpInputs) override;
#endif
	//~ End FUAFAnimNode interface

private:

	/** Brings the children into line with the description, reusing every node it still has a slot for. */
	void ReconcileChildren(UE::UAF::FUAFAnimGraphUpdateContext& Context);

	/** Owned by the ECS component that produced it, which outlives this node. */
	const FMovieSceneAnimMixerContainerDesc& Desc;

	/** The section each child was built for, in child order. */
	TArray<FObjectKey> ChildSections;

	/**
	 * The serial of the slot each child was built from, so a child is only reused while its
	 * description is still the same object.
	 *
	 * A section keeps its identity across a change of shape, but the reconcile replaces the
	 * description rather than rewriting it when the shape differs. Matching on the section alone would
	 * hand the section its old node, which reads a description that no longer exists.
	 */
	TArray<uint64> ChildSerials;

	/** Whether this node put the sequence's clock in effect, and so owes the context a pop. */
	bool bPushedDeltaTime = false;

	/** What the graph was advancing on, offered to the contributions beneath while the push is in effect. */
	FMovieSceneMixerGraphClock GraphClock;
};

} // namespace UE::MovieScene
