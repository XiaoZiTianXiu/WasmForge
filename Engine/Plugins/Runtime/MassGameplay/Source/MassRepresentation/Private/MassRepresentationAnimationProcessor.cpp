// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassRepresentationAnimationProcessor.h"

#include "Engine/World.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassLODFragments.h"
#include "MassRepresentationFragments.h"
#include "MassRepresentationSubsystem.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSequenceTransformProviderData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassRepresentationAnimationProcessor)

UMassConsumeInstancedSkinnedMeshAnimationProcessor::UMassConsumeInstancedSkinnedMeshAnimationProcessor()
	: EntityQuery(*this)
{
	ExecutionFlags = (int32)(EProcessorExecutionFlags::Client | EProcessorExecutionFlags::Standalone);

	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Representation;
	ExecutionOrder.ExecuteAfter.Add(UE::Mass::ProcessorGroupNames::VisualizationProcessing);
	bRequiresGameThreadExecution = true;
}

void UMassConsumeInstancedSkinnedMeshAnimationProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FMassRepresentationFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassRepresentationAnimationFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassRepresentationAnimationBlendSpaceLayersFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FMassRepresentationAnimationManualLayersFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FMassRepresentationLODFragment>(EMassFragmentAccess::ReadOnly);

	EntityQuery.AddSharedRequirement<FMassRepresentationSubsystemSharedFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddSubsystemRequirement<UMassRepresentationSubsystem>(EMassFragmentAccess::ReadWrite);
}

void UMassConsumeInstancedSkinnedMeshAnimationProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	EntityQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& Context)
	{
		UMassRepresentationSubsystem* RepresentationSubsystem = Context.GetSharedFragment<FMassRepresentationSubsystemSharedFragment>().GetRepresentationSubsystem();
		if (!RepresentationSubsystem)
		{
			return;
		}

		FMassInstancedSkinnedMeshInfoArrayView MeshInfos = RepresentationSubsystem->GetMutableInstancedSkinnedMeshInfos();

		const TConstArrayView<FMassRepresentationFragment> RepresentationList = Context.GetFragmentView<FMassRepresentationFragment>();
		const TConstArrayView<FMassRepresentationLODFragment> RepresentationLODList = Context.GetFragmentView<FMassRepresentationLODFragment>();
		const TConstArrayView<FMassRepresentationAnimationFragment> AnimationList = Context.GetFragmentView<FMassRepresentationAnimationFragment>();
		const TConstArrayView<FMassRepresentationAnimationBlendSpaceLayersFragment> AnimationBlendspaceLayersList = Context.GetFragmentView<FMassRepresentationAnimationBlendSpaceLayersFragment>();
		const TConstArrayView<FMassRepresentationAnimationManualLayersFragment> AnimationManualLayersList = Context.GetFragmentView<FMassRepresentationAnimationManualLayersFragment>();

		const bool bHasBlendspaceLayers = (AnimationBlendspaceLayersList.Num() > 0);
		const bool bHasManualLayers = (AnimationManualLayersList.Num() > 0);

		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			const FMassRepresentationLODFragment& RepresentationLOD = RepresentationLODList[EntityIt];
			const FMassRepresentationAnimationFragment& Animation = AnimationList[EntityIt];
			const FMassRepresentationFragment& Representation = RepresentationList[EntityIt];
			const FMassRepresentationAnimationBlendSpaceLayersFragment* AnimationBlendspaceLayers = bHasBlendspaceLayers ? &AnimationBlendspaceLayersList[EntityIt] : nullptr;
			const FMassRepresentationAnimationManualLayersFragment* AnimationManualLayers = bHasManualLayers ? &AnimationManualLayersList[EntityIt] : nullptr;

			if (Representation.CurrentRepresentation == EMassRepresentationType::SkinnedMeshInstance)
			{
				const int32 MeshInfoIndex = Representation.SkinnedMeshDescHandle.ToIndex();
				if (ensureMsgf(MeshInfos.IsValidIndex(MeshInfoIndex), TEXT("Invalid handle index %u for MeshInfos View"), MeshInfoIndex))
				{
					UpdateMeshAnimation(Context.GetEntity(EntityIt), MeshInfos[MeshInfoIndex], Animation, AnimationBlendspaceLayers, AnimationManualLayers, RepresentationLOD.LODSignificance, Representation.PrevLODSignificance);
				}
			}
		}
	});
}


void UMassConsumeInstancedSkinnedMeshAnimationProcessor::UpdateMeshAnimation(
	FMassEntityHandle EntityHandle,
	FMassInstancedSkinnedMeshInfo& MeshInfo,
	const FMassRepresentationAnimationFragment& AnimationFragment,
	const FMassRepresentationAnimationBlendSpaceLayersFragment* AnimationBlendspaceLayersFragment,
	const FMassRepresentationAnimationManualLayersFragment* AnimationManualLayersFragment,
	const float LODSignificance,
	const float PrevLODSignificance)
{
	FMassInstancedAnimationBatchData BatchData(AnimationFragment.AnimData);

	if (AnimationBlendspaceLayersFragment && !AnimationBlendspaceLayersFragment->BlendSpaceLayers.IsEmpty())
	{
		BatchData.BlendSpaceLayers = AnimationBlendspaceLayersFragment->BlendSpaceLayers;
	}

	if (AnimationManualLayersFragment && !AnimationManualLayersFragment->ManualLayers.IsEmpty())
	{
		BatchData.ManualLayers = AnimationManualLayersFragment->ManualLayers;
	}

	MeshInfo.AddBatchedAnimationData(EntityHandle, BatchData, LODSignificance, PrevLODSignificance);
}
