// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/UniquePtr.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAFAssetInstance.h"

#include "MovieSceneAnimMixerOpNode.generated.h"

/**
 * A description whose node contributes one AnimOp on top of its child.
 *
 * Derive to add an operation: supply the op from CreateOp, and copy any values that change per
 * frame across in RefreshOp. Saves writing a node class per operation, which is otherwise required
 * because a node names its op as a concrete member.
 */
USTRUCT(meta=(Hidden))
struct FMovieSceneAnimMixerOpDesc : public UE::UAF::FUAFModifierAnimNodeDesc
{
	GENERATED_BODY()

	/** Creates the op, once, when the node is built. Returning null makes the node a passthrough. */
	virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const
	{
		return nullptr;
	}

	/**
	 * Copies this description's current values onto the op, every update.
	 *
	 * Op is the instance CreateOp returned, so an implementation may cast it to its own op type.
	 * Variables is what a bound value resolves against; null leaves it at its constant.
	 */
	virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
	{
	}

	//~ Begin FUAFAnimNodeDesc interface
	MOVIESCENEANIMMIXER_API virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
	//~ End FUAFAnimNodeDesc interface
};

/**
 * A description whose node combines two poses with one AnimOp.
 *
 * The modifier form above wraps a single child, so it cannot host an operation that consumes two
 * poses. Blends, accumulates and additive applies use this instead.
 */
USTRUCT(meta=(Hidden))
struct FMovieSceneAnimMixerCombineDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	UPROPERTY()
	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Base;

	UPROPERTY()
	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Layer;

	/** Creates the op, once, when the node is built. It must consume two poses and produce one. */
	virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const
	{
		return nullptr;
	}

	/** Copies this description's current values onto the op, every update. */
	virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
	{
	}

	//~ Begin FUAFAnimNodeDesc interface
	MOVIESCENEANIMMIXER_API virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
	//~ End FUAFAnimNodeDesc interface
};

namespace UE::MovieScene
{

/** Runs the op its description supplies after the child it wraps has evaluated. */
class FMovieSceneAnimMixerOpNode : public UE::UAF::FUAFModifierAnimNode
{
public:

	typedef FMovieSceneAnimMixerOpDesc DescType;

	MOVIESCENEANIMMIXER_API explicit FMovieSceneAnimMixerOpNode(
		UE::UAF::FUAFAnimGraphUpdateContext& Context,
		const FMovieSceneAnimMixerOpDesc& InDesc);

#if UAF_TRACE_ENABLED
	MOVIESCENEANIMMIXER_API virtual FString GetDebugName() const override;
	MOVIESCENEANIMMIXER_API virtual UStruct* GetDebugStruct() const override;
#endif

protected:

	//~ Begin FUAFAnimNode interface
	MOVIESCENEANIMMIXER_API virtual void PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context) override;
	//~ End FUAFAnimNode interface

private:

	/** Owned by the ECS component that produced it, which outlives this node. */
	const FMovieSceneAnimMixerOpDesc& Desc;

	TUniquePtr<UE::UAF::FUAFAnimOp> Op;
};

/** Runs the op its description supplies after both of its children have evaluated. */
class FMovieSceneAnimMixerCombineNode : public UE::UAF::FUAFAnimNode
{
public:

	typedef FMovieSceneAnimMixerCombineDesc DescType;

	MOVIESCENEANIMMIXER_API explicit FMovieSceneAnimMixerCombineNode(
		UE::UAF::FUAFAnimGraphUpdateContext& Context,
		const FMovieSceneAnimMixerCombineDesc& InDesc);

#if UAF_TRACE_ENABLED
	MOVIESCENEANIMMIXER_API virtual FString GetDebugName() const override;
	MOVIESCENEANIMMIXER_API virtual UStruct* GetDebugStruct() const override;
#endif

protected:

	//~ Begin FUAFAnimNode interface
	MOVIESCENEANIMMIXER_API virtual void PostUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context) override;
	//~ End FUAFAnimNode interface

private:

	/** Owned by the ECS component that produced it, which outlives this node. */
	const FMovieSceneAnimMixerCombineDesc& Desc;

	TUniquePtr<UE::UAF::FUAFAnimOp> Op;
};

} // namespace UE::MovieScene
