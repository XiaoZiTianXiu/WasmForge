// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassReplicationTransformHandlers.h"
#include "MassClientBubbleHandler.h"
#include "MassClientBubbleInfoBase.h"
#include "MassEntityView.h"
#include "MassCharacterReplicator.h"

#include "MassCharacterBubble.generated.h"

#define UE_API MASSCHARACTERSRUNTIME_API

class FMassCharacterClientBubbleHandler : public TClientBubbleHandlerBase<FMassCharacterFastArrayItem>
{
protected:
#if UE_REPLICATION_COMPILE_CLIENT_CODE
	using FDataHandlerPack = UE::Mass::Replication::TClientBubbleDataHandlerPack<FMassClientBubbleCompressedCharacterHandler, FMassClientBubbleInstancedAnimationHandler, FMassClientBubbleVisualizationHandler>;
	UE_API virtual void PostReplicatedAdd(const TArrayView<int32> AddedIndices, int32 FinalSize) override;
	UE_API virtual void PostReplicatedChange(const TArrayView<int32> ChangedIndices, int32 FinalSize) override;

	UE_API void PostReplicatedChangeEntity(const FMassEntityView& EntityView, const FReplicatedCharacterAgent& Item) const;

	/** One-shot ISM visualization setup for entities that have visualization data but no handle yet. */
	UE_API void SetupVisualizationForEntities(const TArrayView<int32> Indices) const;
#endif //UE_REPLICATION_COMPILE_CLIENT_CODE
};

/** Mass client bubble, there will be one of these per client and it will handle replicating the fast array of Agents between the server and clients */
USTRUCT()
struct FMassCharacterClientBubbleSerializer : public FMassClientBubbleSerializerBase
{
	GENERATED_BODY()

	FMassCharacterClientBubbleSerializer()
	{
		Bubble.Initialize(CharacterItems, *this);
	};
		
	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParams)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FMassCharacterFastArrayItem, FMassCharacterClientBubbleSerializer>(CharacterItems, DeltaParams, *this);
	}

public:
	FMassCharacterClientBubbleHandler Bubble;

protected:
	/** Fast Array of Agents for efficient replication. Maintained as a freelist on the server, to keep index consistency as indexes are used as Handles into the Array 
	 *  Note array order is not guaranteed between server and client so handles will not be consistent between them, FMassNetworkID will be.
	 */
	UPROPERTY(Transient)
	TArray<FMassCharacterFastArrayItem> CharacterItems;
};

template<>
struct TStructOpsTypeTraits<FMassCharacterClientBubbleSerializer> : public TStructOpsTypeTraitsBase2<FMassCharacterClientBubbleSerializer>
{
	enum
	{
		WithNetDeltaSerializer = true,
		WithCopy = false,
	};
};

/**
 *  This class will allow us to replicate Mass data based on the fidelity required for each player controller. There is one AMassReplicationActor per PlayerController and 
 *  which is also its owner.
 */
UCLASS(MinimalAPI)
class AMassCharacterClientBubbleInfo : public AMassClientBubbleInfoBase
{
	GENERATED_BODY()

public:
	UE_API AMassCharacterClientBubbleInfo(const FObjectInitializer& ObjectInitializer);

	FMassCharacterClientBubbleSerializer& GetCharacterSerializer() { return CharacterSerializer; }

protected:
	UE_API virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(Replicated, Transient)
	FMassCharacterClientBubbleSerializer CharacterSerializer;
};

#undef UE_API
