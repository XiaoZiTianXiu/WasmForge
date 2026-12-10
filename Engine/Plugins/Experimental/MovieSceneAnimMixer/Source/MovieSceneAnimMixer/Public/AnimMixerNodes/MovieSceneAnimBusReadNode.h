// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimMixerComponentTypes.h"
#include "CoreTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtr.h"

#include "MovieSceneAnimBusReadNode.generated.h"

class UMovieSceneAnimMixerSystem;
struct FMovieSceneAnimBusData;

/**
 * Pulls the pose another mixer wrote to a named bus.
 *
 * The bus writer publishes its tree rather than a pose, so the reader evaluates it in place and in
 * the context it is being read from, instead of replaying a pose captured somewhere else.
 */
USTRUCT(meta=(Hidden))
struct FMovieSceneAnimBusReadDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	UPROPERTY()
	FName BusName;

	FObjectKey BoundObjectKey;

	TWeakObjectPtr<UMovieSceneAnimMixerSystem> MixerSystem;

	/**
	 * What the bus held when the tree this description belongs to was built. Filled in by the mixer
	 * as it copies the description into the tree, so the node never reads the mixer system from the
	 * thread its graph updates on.
	 */
	TSharedPtr<FMovieSceneAnimBusData> BusData;

	MOVIESCENEANIMMIXER_API virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
};

namespace UE::MovieScene
{

/**
 * Hosts whatever tree the named bus is publishing, rebuilding only when that tree changes shape.
 *
 * The bus writer publishes a fresh tree every evaluation. This node reconciles each one into a copy it
 * owns, on the thread its graph updates on, so the nodes beneath it keep their state and no other
 * thread ever writes the descriptions they read. Owning the copy rather than the published tree keeps
 * two readers of one bus, possibly on different threads, from reconciling into the same storage.
 */
class FMovieSceneAnimBusReadNode : public UE::UAF::FUAFAnimNode
{
public:

	typedef FMovieSceneAnimBusReadDesc DescType;

	MOVIESCENEANIMMIXER_API explicit FMovieSceneAnimBusReadNode(
		UE::UAF::FUAFAnimGraphUpdateContext& Context,
		const FMovieSceneAnimBusReadDesc& InDesc);

#if UAF_TRACE_ENABLED
	MOVIESCENEANIMMIXER_API virtual FString GetDebugName() const override;
	MOVIESCENEANIMMIXER_API virtual UStruct* GetDebugStruct() const override;
#endif

protected:

	//~ Begin FUAFAnimNode interface
	MOVIESCENEANIMMIXER_API virtual void PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context) override;
	//~ End FUAFAnimNode interface

private:

	/** Re-read each update, because the bus is republished as the writing mixer changes. */
	const FMovieSceneAnimBusReadDesc& Desc;

	/** The publication seen last, so one the bus republishes unchanged is not reconciled again. */
	FAnimMixerNodeDescPtr LastPublished;

	/** This node's own copy of the published tree, which is what the nodes beneath it read. */
	FAnimMixerNodeDescPtr HostedTree;
};

} // namespace UE::MovieScene
