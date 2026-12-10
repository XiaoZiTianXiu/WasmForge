// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassReplicationProcessor.h"
#include "MassReplicationTransformHandlers.h"
#include "MassReplicationTypes.h"
#include "MassReplicationTemplates.h"
#include "MassClientBubbleHandler.h"
#include "MassMovementFragments.h"
#include "MassCharacterFragments.h"

#include "MassCharacterReplicator.generated.h"

#define UE_API MASSCHARACTERSRUNTIME_API

USTRUCT()
struct FReplicatedCompressedCharacterData
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	FVector_NetQuantize Location;
	
	UPROPERTY(Transient)
	uint8 Rotation = 0; // 0-256 is 0-360 degrees Yaw

	UPROPERTY(Transient)
	FVector_NetQuantize VelocityTimes100;
};

USTRUCT()
struct FReplicatedVisualizationData
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	FMassCharacterVisualizationKey VisualizationData;

	FReplicatedVisualizationData& operator=(const FMassCharacterVisualizationFragment& Fragment)
	{
		VisualizationData = Fragment.VisualizationData;
		return *this;
	}
};

USTRUCT()
struct FReplicatedInstancedAnimationData
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	uint8 AnimationIndex = 0;

	UPROPERTY(Transient)
	TArray<FMassBlendSpaceLayerData> ReplicatedBlendSpaceData;

	UPROPERTY(Transient)
	TArray<FMassManualLayerData> ReplicatedManualData;
};

namespace UE::Mass::Replication
{
	template<>
	struct TReplicationTraits<FReplicatedCompressedCharacterData>
	{
		static void ExtractData(const FTransformFragment& TransformFrag, FReplicatedCompressedCharacterData& OutData)
		{
			const FTransform& EntityTransform = TransformFrag.GetTransform();
			OutData.Location = EntityTransform.GetLocation();
			OutData.Rotation = FMath::RoundToInt(EntityTransform.Rotator().Yaw / 360.0f * 256) % 256;
		}

		static void ExtractData(const FMassVelocityFragment& VelocityFrag, FReplicatedCompressedCharacterData& OutData)
		{
			OutData.VelocityTimes100 = VelocityFrag.Value * 100;
		}

		static void ApplyData(FMassCharacterReplicatedTransformFragment& ReplicatedTransformFrag, const FReplicatedCompressedCharacterData& Data)
		{
			ReplicatedTransformFrag.ReplicatedLocation = Data.Location;
			ReplicatedTransformFrag.ExtrapolatedLocation = Data.Location;
			ReplicatedTransformFrag.ReplicatedYaw = Data.Rotation * 360.0f / 256.0f;
		}

		static void ApplyData(FMassVelocityFragment& VelocityFrag, const FReplicatedCompressedCharacterData& Data)
		{
			VelocityFrag.Value = Data.VelocityTimes100 * 0.01f;
		}

		static bool IsDirty(const FReplicatedCompressedCharacterData& OldData, const FReplicatedCompressedCharacterData& NewData)
		{
			constexpr float PositionTolerance = UE::Mass::Replication::PositionReplicateTolerance;
			constexpr float VelocityTolerance = UE::Mass::Replication::PositionReplicateTolerance * 100;
			return !OldData.Location.Equals(NewData.Location, PositionTolerance)
				|| (OldData.Rotation != NewData.Rotation)
				|| !OldData.VelocityTimes100.Equals(NewData.VelocityTimes100, VelocityTolerance);
		}
	};

	template<>
	struct TReplicationTraits<FReplicatedVisualizationData>
	{
		/** We don't want to modify FReplicatedVisualizationData once it gets replicated */
		static constexpr bool bSkipEntityModification = true;

		static void ApplyData(FMassCharacterVisualizationFragment& Fragment, const FReplicatedVisualizationData& Data)
		{
			Fragment.VisualizationData = Data.VisualizationData;
		}
	};

	template<>
	struct TReplicationTraits<FReplicatedInstancedAnimationData>
	{
		// @todo: BlendSpace and Manual layer data is replicated as full TArrays with no
		// quantization or delta compression. Profile to determine best course of action
		static void ExtractData(const FMassCharacterInstancedAnimationFragment& Fragment, FReplicatedInstancedAnimationData& OutData)
		{
			OutData.AnimationIndex = Fragment.AnimationIndex;
			OutData.ReplicatedBlendSpaceData = Fragment.BlendSpaceLayers;
			OutData.ReplicatedManualData = Fragment.ManualLayers;
		}

		static void ApplyData(FMassCharacterInstancedAnimationFragment& Fragment, const FReplicatedInstancedAnimationData& Data)
		{
			Fragment.AnimationIndex = Data.AnimationIndex;
			Fragment.BlendSpaceLayers = Data.ReplicatedBlendSpaceData;
			Fragment.ManualLayers = Data.ReplicatedManualData;
		}

		static bool IsDirty(const FReplicatedInstancedAnimationData& Old, const FReplicatedInstancedAnimationData& New)
		{
			if (Old.AnimationIndex != New.AnimationIndex)
			{
				return true;
			}
			else if (Old.ReplicatedBlendSpaceData.Num() != New.ReplicatedBlendSpaceData.Num())
			{
				return true;
			}
			else if (Old.ReplicatedManualData.Num() != New.ReplicatedManualData.Num())
			{
				return true;
			}

			
			constexpr float AnimDataTolerance = KINDA_SMALL_NUMBER;

			for (int32 BlendLayerIndex = 0; BlendLayerIndex < Old.ReplicatedBlendSpaceData.Num(); ++BlendLayerIndex)
			{
				const FMassBlendSpaceLayerData& OldBlendSpaceData = Old.ReplicatedBlendSpaceData[BlendLayerIndex];
				const FMassBlendSpaceLayerData& NewBlendSpaceData = New.ReplicatedBlendSpaceData[BlendLayerIndex];
				if (OldBlendSpaceData.LayerIndex != NewBlendSpaceData.LayerIndex
					|| OldBlendSpaceData.Data.BlendSpaceIndex != NewBlendSpaceData.Data.BlendSpaceIndex
					|| !OldBlendSpaceData.Data.BlendPosition.Equals(NewBlendSpaceData.Data.BlendPosition, AnimDataTolerance)
					|| !FMath::IsNearlyEqual(OldBlendSpaceData.Data.PlayRate, NewBlendSpaceData.Data.PlayRate, AnimDataTolerance)
					|| !FMath::IsNearlyEqual(OldBlendSpaceData.Data.BlendTime, NewBlendSpaceData.Data.BlendTime, AnimDataTolerance)
					|| OldBlendSpaceData.Data.LoopMode != NewBlendSpaceData.Data.LoopMode)
				{
					return true;
				}
			}
			
			for (int32 ManualLayerIndex = 0; ManualLayerIndex < Old.ReplicatedManualData.Num(); ++ManualLayerIndex)
			{
				const FMassManualLayerData& OldManualData = Old.ReplicatedManualData[ManualLayerIndex];
				const FMassManualLayerData& NewManualData = New.ReplicatedManualData[ManualLayerIndex];
				if (OldManualData.LayerIndex != NewManualData.LayerIndex
					|| OldManualData.Data.SequenceIndex != NewManualData.Data.SequenceIndex
					|| !FMath::IsNearlyEqual(OldManualData.Data.Position, NewManualData.Data.Position)
					|| !FMath::IsNearlyEqual(OldManualData.Data.BlendTime, NewManualData.Data.BlendTime)
					|| OldManualData.Data.LoopMode != NewManualData.Data.LoopMode)
				{
					return true;
				}
			}

			return false;
		}
	};
}

// Server-side handler: extracts FTransformFragment + FMassVelocityFragment for replication
using FMassReplicationProcessorCompressedCharacterHandler = UE::Mass::Replication::TReplicationProcessorHandler<FReplicatedCompressedCharacterData, FTransformFragment, FMassVelocityFragment>;
// Client-side handler: applies into FMassCharacterReplicatedTransformFragment + FMassVelocityFragment
using FMassClientBubbleCompressedCharacterHandler = UE::Mass::Replication::TClientBubbleFragmentHandler<FReplicatedCompressedCharacterData, FMassCharacterReplicatedTransformFragment, FMassVelocityFragment>;
UE_MASSREPLICATION_DECLARE_HANDLERS(Visualization, FReplicatedVisualizationData, FMassCharacterVisualizationFragment);
UE_MASSREPLICATION_DECLARE_HANDLERS(InstancedAnimation, FReplicatedInstancedAnimationData, FMassCharacterInstancedAnimationFragment);

/** The data that is replicated specific to each Character agent */
USTRUCT()
struct FReplicatedCharacterAgent : public FReplicatedAgentBase
{
	GENERATED_BODY()

	UE_MASSREPLICATION_DECLARE_ACCESSORS();

private:
	UPROPERTY(Transient)
	FReplicatedCompressedCharacterData CompressedCharacter;

	UPROPERTY(Transient)
	FReplicatedInstancedAnimationData InstancedAnimation;

	UPROPERTY(Transient)
	FReplicatedVisualizationData Visualization;
};

// Template accessor specializations (must be outside struct at namespace scope)
UE_MASSREPLICATION_IMPLEMENT_ACCESSOR(FReplicatedCharacterAgent, FReplicatedCompressedCharacterData, CompressedCharacter)
UE_MASSREPLICATION_IMPLEMENT_ACCESSOR(FReplicatedCharacterAgent, FReplicatedInstancedAnimationData, InstancedAnimation)
UE_MASSREPLICATION_IMPLEMENT_ACCESSOR(FReplicatedCharacterAgent, FReplicatedVisualizationData, Visualization)

/** Fast array item for efficient agent replication. Remember to make this dirty if any FReplicatedCharacterAgent member variables are modified */
USTRUCT()
struct FMassCharacterFastArrayItem : public FMassFastArrayItemBase
{
	GENERATED_BODY()

	/** This typedef is required to be provided in FMassFastArrayItemBase derived classes (with the associated FReplicatedAgentBase derived class) */
	using FReplicatedAgentType = FReplicatedCharacterAgent;

	FMassCharacterFastArrayItem() = default;
	FMassCharacterFastArrayItem(const FReplicatedCharacterAgent& InAgent, const FMassReplicatedAgentHandle InHandle)
		: FMassFastArrayItemBase(InHandle)
		, Agent(InAgent)
	{}

	UPROPERTY()
	FReplicatedCharacterAgent Agent;
};

/** Class that handles replication and only runs on the server. It queries Mass entity fragments and sets those values when appropriate using the MassClientBubbleHandler. */
UCLASS(MinimalAPI)
class UMassCharacterReplicator : public UMassReplicatorBase
{
	GENERATED_BODY()

	using FDataHandlerPack = UE::Mass::Replication::TReplicationProcessorHandlerPack<FMassReplicationProcessorCompressedCharacterHandler, FMassReplicationProcessorInstancedAnimationHandler, FMassReplicationProcessorVisualizationHandler>;

public:
	/**
	 * Overridden to add specific entity query requirements for replication.
	 * Usually we add replication processor handler requirements.
	 */
	UE_API virtual void AddRequirements(FMassEntityQuery& EntityQuery) override;
	
	/**
	 * Overridden to process the client replication.
	 * This methods should call CalculateClientReplication with the appropriate callback implementation.
	 */
	UE_API virtual void ProcessClientReplication(FMassExecutionContext& Context, FMassReplicationContext& ReplicationContext) override;
};

#undef UE_API
