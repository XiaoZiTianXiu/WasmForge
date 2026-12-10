// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimSequenceTransformProviderBuilder.h"

#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Animation/Skeleton.h"
#include "Animation/SkeletonRemappingRegistry.h"
#include "Components/InstancedSkinnedMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Skinning/AnimSequenceTransformProviderCommon.h"

#define LOCTEXT_NAMESPACE "AnimSequenceTransformProviderBuilder"

UAnimSequenceTransformProviderBuilder* UAnimSequenceTransformProviderBuilder::MakeBuilder(USkinnedAsset* SkinnedAsset)
{
	UAnimSequenceTransformProviderBuilder* Builder = NewObject<UAnimSequenceTransformProviderBuilder>();
	Builder->TargetSkinnedAsset = SkinnedAsset;
	return Builder;
}

UAnimSequenceTransformProviderBuilder* UAnimSequenceTransformProviderBuilder::MakeBuilderFromProvider(UAnimSequenceTransformProviderData* ProviderData)
{
	if (!ProviderData || !ProviderData->GetSkinnedAsset())
	{
		UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: cannot build from a null provider or provider without a skinned asset.");
		return nullptr;
	}

	UAnimSequenceTransformProviderBuilder* Builder = MakeBuilder(ProviderData->GetSkinnedAsset());
	Builder->PendingLayers = ProviderData->GetLayers();
	Builder->PendingBlendSpaces = ProviderData->GetBlendSpaces();
	Builder->MirrorDataTable = ProviderData->GetMirrorDataTable();

	// Copied verbatim rather than through AddSequence: declaration indices have to line up with the
	// source provider for the copied blend spaces to resolve, so a null entry must survive to be
	// rejected by Validate rather than silently shifting everything after it.
	Builder->PendingSequences = ProviderData->GetSequences();

	Builder->bEnablePoseMirroring = ProviderData->IsPoseMirroringEnabled();
	Builder->bEnableBlendTracking = ProviderData->bEnableBlendTracking;
	Builder->bEnableRootMotion = ProviderData->bEnableRootMotion;
	Builder->SetBoundsQuality(ProviderData->GetBoundsQuality());
	return Builder;
}

int32 UAnimSequenceTransformProviderBuilder::AddLayer(const FAnimSequenceTransformProviderLayer& Layer)
{
	return PendingLayers.Add(Layer);
}

int32 UAnimSequenceTransformProviderBuilder::AddSequence(const FAnimSequenceTransformProviderSequence& Sequence)
{
	if (!Sequence.Sequence)
	{
		return INDEX_NONE;
	}

	// Duplicates are legal: the same asset may appear twice with different play rates, and
	// declaration indices must mirror the source order so blend space samples resolve.
	return PendingSequences.Add(Sequence);
}

int32 UAnimSequenceTransformProviderBuilder::AddBlendSpace(const FAnimSequenceTransformProviderBlendSpace& BlendSpace)
{
	if (!BlendSpace.BlendSpace)
	{
		return INDEX_NONE;
	}

	return PendingBlendSpaces.Add(BlendSpace);
}

void UAnimSequenceTransformProviderBuilder::SetMirrorDataTable(UMirrorDataTable* InMirrorDataTable)
{
	MirrorDataTable = InMirrorDataTable;
}

void UAnimSequenceTransformProviderBuilder::SetEnablePoseMirroring(bool bEnable)
{
	bEnablePoseMirroring = bEnable;
}

void UAnimSequenceTransformProviderBuilder::SetEnableBlendTracking(bool bEnable)
{
	bEnableBlendTracking = bEnable;
}

void UAnimSequenceTransformProviderBuilder::SetEnableRootMotion(bool bEnable)
{
	bEnableRootMotion = bEnable;
}

void UAnimSequenceTransformProviderBuilder::SetBoundsQuality(EAnimSequenceBoundsQuality InQuality)
{
	BoundsQuality = InQuality;
}

int32 UAnimSequenceTransformProviderBuilder::FindSequence(const UAnimSequence* Sequence, bool bMirrored) const
{
	return PendingSequences.IndexOfByPredicate([Sequence, bMirrored](const FAnimSequenceTransformProviderSequence& Pending)
	{
		return Pending.Sequence == Sequence && Pending.bMirrored == bMirrored;
	});
}

void UAnimSequenceTransformProviderBuilder::ValidateBlendSpaces(TArray<FText>& OutErrors) const
{
	for (int32 BlendSpaceIndex = 0; BlendSpaceIndex < PendingBlendSpaces.Num(); ++BlendSpaceIndex)
	{
		const UBlendSpace* BlendSpace = PendingBlendSpaces[BlendSpaceIndex].BlendSpace;
		if (!BlendSpace)
		{
			OutErrors.Add(FText::Format(LOCTEXT("NullBuilderBlendSpace", "Blend space {0} is null."), BlendSpaceIndex));
			continue;
		}

		// Matches instance resolution, so a blend space that validates here can always create a render proxy.
		if (BlendSpace->GetBlendSamples().IsEmpty())
		{
			OutErrors.Add(FText::Format(LOCTEXT("EmptyBuilderBlendSpace", "Blend space {0} has no samples."), BlendSpaceIndex));
			continue;
		}

		bool bReportedMirrorTable = false;
		for (const FBlendSample& Sample : BlendSpace->GetBlendSamples())
		{
			const UAnimSequence* SampleSequence = Cast<UAnimSequence>(Sample.Animation);
			const int32 SequenceIndex = SampleSequence ? FindSequence(SampleSequence, Sample.bMirror) : INDEX_NONE;
			if (SequenceIndex == INDEX_NONE || SequenceIndex > FAnimSequenceTrackPackedData::MaxBlendSpaceSampleSequenceIndex)
			{
				OutErrors.Add(FText::Format(LOCTEXT("UnresolvedBuilderBlendSpaceSample", "Blend space {0} contains a sample that is not a declared builder sequence with the same mirror state."), BlendSpaceIndex));
				break;
			}

			if (Sample.bMirror && !bReportedMirrorTable && (!MirrorDataTable || BlendSpace->GetMirrorDataTable() != MirrorDataTable))
			{
				bReportedMirrorTable = true;
				OutErrors.Add(FText::Format(LOCTEXT("BuilderBlendSpaceMirrorTableMismatch", "Blend space {0} has mirrored samples, but its mirror data table does not match the builder's."), BlendSpaceIndex));
			}
		}
	}
}

void UAnimSequenceTransformProviderBuilder::ValidateContents(TArray<FText>& OutErrors) const
{
	if (!TargetSkinnedAsset)
	{
		OutErrors.Add(LOCTEXT("NoSkinnedAsset", "No skinned asset was supplied."));
	}

	if (PendingSequences.IsEmpty())
	{
		OutErrors.Add(LOCTEXT("NoSequences", "At least one sequence is required."));
	}

	for (const FAnimSequenceTransformProviderSequence& Pending : PendingSequences)
	{
		const USkeleton* SourceSkeleton = Pending.Sequence ? Pending.Sequence->GetSkeleton() : nullptr;
		const USkeleton* TargetSkeleton = TargetSkinnedAsset ? TargetSkinnedAsset->GetSkeleton() : nullptr;
		const bool bHasCompatibleSkeleton = SourceSkeleton && TargetSkeleton &&
			(SourceSkeleton == TargetSkeleton || UE::Anim::FSkeletonRemappingRegistry::Get().GetRemapping(SourceSkeleton, TargetSkeleton).IsValid());

		if (!bHasCompatibleSkeleton)
		{
			OutErrors.Add(FText::Format(
				LOCTEXT("InvalidSequence", "Sequence '{0}' has no compatible skeleton."),
				FText::FromString(Pending.Sequence ? Pending.Sequence->GetName() : TEXT("None"))));
		}
	}

	if (PendingSequences.Num() > FAnimSequenceTrackPackedData::MaxSequenceIndex + 1)
	{
		OutErrors.Add(FText::Format(
			LOCTEXT("TooManySequences", "The provider declares {0} sequences, which exceeds the {1} sequence limit."),
			PendingSequences.Num(),
			FAnimSequenceTrackPackedData::MaxSequenceIndex + 1));
	}

	if (PendingBlendSpaces.Num() > FAnimSequenceTrackPackedData::MaxBlendSpaceIndex + 1)
	{
		OutErrors.Add(FText::Format(
			LOCTEXT("TooManyBlendSpaces", "The provider declares {0} blend spaces, which exceeds the {1} blend space limit."),
			PendingBlendSpaces.Num(),
			FAnimSequenceTrackPackedData::MaxBlendSpaceIndex + 1));
	}

	ValidateBlendSpaces(OutErrors);

	if (!PendingLayers.IsEmpty())
	{
		const FAnimSequenceTransformProviderLayer& BaseLayer = PendingLayers[0];
		if (BaseLayer.BlendMode != EAnimSequenceTransformProviderLayerBlendMode::Override ||
			BaseLayer.BoneMaskProfileName != NAME_None || BaseLayer.bMeshSpaceRotation)
		{
			OutErrors.Add(LOCTEXT("InvalidBaseLayer", "Layer 0 must be the default override layer."));
		}
	}

	if (PendingLayers.Num() > ASTP_MAX_ANIM_SEQUENCE_LAYERS)
	{
		OutErrors.Add(FText::Format(
			LOCTEXT("TooManyLayers", "The provider exceeds the {0} layer limit."),
			ASTP_MAX_ANIM_SEQUENCE_LAYERS));
	}

	const bool bHasAdditiveLayer = PendingLayers.ContainsByPredicate([](const FAnimSequenceTransformProviderLayer& Layer)
	{
		return Layer.BlendMode == EAnimSequenceTransformProviderLayerBlendMode::Additive;
	});

	if (BoundsQuality == EAnimSequenceBoundsQuality::PerSequence && bHasAdditiveLayer)
	{
		OutErrors.Add(LOCTEXT("PerSequenceBoundsWithAdditiveLayer", "PerSequence bounds cannot be used with additive layers. Use Conservative or PerPose bounds."));
	}
}

bool UAnimSequenceTransformProviderBuilder::Validate(TArray<FText>& OutErrors) const
{
	OutErrors.Reset();
	ValidateContents(OutErrors);

	if (const FSkeletalMeshRenderData* RenderData = TargetSkinnedAsset ? TargetSkinnedAsset->GetResourceForRendering() : nullptr)
	{
		// Without an owner, socket bones are excluded and every non-Nanite LOD is checked. Build checks the owner's settings instead.
		ValidateBoneLimits(*RenderData, TargetSkinnedAsset->GetMinLodIdx(), RenderData->LODRenderData.Num(), false, OutErrors);
	}

	return OutErrors.IsEmpty();
}

void UAnimSequenceTransformProviderBuilder::ValidateBoneLimits(
	const FSkeletalMeshRenderData& RenderData,
	int32 MinLODIndex,
	int32 EndLODIndex,
	bool bIncludeSocketBones,
	TArray<FText>& OutErrors) const
{
	const bool bMeshSpace = PendingLayers.ContainsByPredicate([](const FAnimSequenceTransformProviderLayer& Layer)
	{
		return Layer.bMeshSpaceRotation;
	});

	constexpr int32 MaxBones = ASTP_MAX_BONES_PER_GROUP;
	constexpr int32 MaxMeshSpaceBones = ASTP_MAX_BONES_PER_GROUP_MESHSPACE;
	constexpr int32 MaxPerPoseBones = ASTP_MAX_DYNAMIC_BOUNDS_COMPACT_BONES;
	const int32 BoneLimit = bMeshSpace ? MaxMeshSpaceBones : MaxBones;
	const int32 PerPoseBoneLimit = BoundsQuality == EAnimSequenceBoundsQuality::PerPose ? MaxPerPoseBones : BoneLimit;

	// Counts mirror partners the same way proxy creation does.
	const FAnimSequenceMirrorSnapshot MirrorSnapshot = FAnimSequenceMirrorSnapshot::Build(MirrorDataTable, TargetSkinnedAsset);
	TArray<FBoneIndexType> LODBonesScratch;
	for (int32 LODIndex = MinLODIndex; LODIndex < EndLODIndex; ++LODIndex)
	{
		const int32 NumRequiredBones = UE::AnimSequenceTransformProvider::GatherLODBones(*TargetSkinnedAsset, RenderData.LODRenderData[LODIndex], bIncludeSocketBones, MirrorSnapshot, LODBonesScratch).Num();
		if (NumRequiredBones > BoneLimit)
		{
			OutErrors.Add(FText::Format(
				LOCTEXT("TooManyBones", "The target mesh LOD {0} has {1} bones, which exceeds the {2} bone limit."),
				LODIndex,
				NumRequiredBones,
				BoneLimit));
		}
		else if (BoundsQuality == EAnimSequenceBoundsQuality::PerPose && NumRequiredBones > PerPoseBoneLimit)
		{
			OutErrors.Add(FText::Format(
				LOCTEXT("TooManyPerPoseBones", "The target mesh LOD {0} has {1} bones, which exceeds the {2} bone PerPose bounds limit."),
				LODIndex,
				NumRequiredBones,
				PerPoseBoneLimit));
		}
	}
}

bool UAnimSequenceTransformProviderBuilder::ValidateOwnerBoneLimits(const UInstancedSkinnedMeshComponent& Owner, TArray<FText>& OutErrors) const
{
	const FSkeletalMeshRenderData* RenderData = TargetSkinnedAsset->GetResourceForRendering();
	if (!RenderData)
	{
		return true;
	}

	// Matches IsValidFor: the owner decides whether sockets join the bone map and whether Nanite registers only LOD 0.
	const bool bIsNaniteMesh = Owner.ShouldNaniteSkin();
	if (bIsNaniteMesh && (!RenderData->LODRenderData.IsValidIndex(0) || RenderData->LODRenderData[0].RequiredBones.IsEmpty()))
	{
		OutErrors.Add(LOCTEXT("MissingNaniteLOD0", "The owner renders with Nanite, which requires LOD 0 render data (set MinLodLevel = 0)."));
		return false;
	}

	int32 MinLODIndex = 0;
	int32 EndLODIndex = 0;
	UE::AnimSequenceTransformProvider::GetRegisteredLODRange(*TargetSkinnedAsset, *RenderData, bIsNaniteMesh, MinLODIndex, EndLODIndex);

	const int32 NumErrors = OutErrors.Num();
	ValidateBoneLimits(*RenderData, MinLODIndex, EndLODIndex, Owner.ShouldForceAnimateSockets(), OutErrors);
	return OutErrors.Num() == NumErrors;
}

UAnimSequenceTransformProviderDataInstance* UAnimSequenceTransformProviderBuilder::Build(UInstancedSkinnedMeshComponent* Owner, TArray<FText>& OutErrors)
{
	OutErrors.Reset();
	ValidateContents(OutErrors);
	if (!OutErrors.IsEmpty())
	{
		return nullptr;
	}

	if (!Owner)
	{
		OutErrors.Add(LOCTEXT("MissingOwner", "An owner component is required."));
		return nullptr;
	}

	if (Owner->GetSkinnedAsset() != TargetSkinnedAsset)
	{
		OutErrors.Add(LOCTEXT("OwnerMeshMismatch", "The owner component uses a different skinned asset."));
		return nullptr;
	}

	if (!ValidateOwnerBoneLimits(*Owner, OutErrors))
	{
		return nullptr;
	}

	UAnimSequenceTransformProviderDataInstance* Instance = NewObject<UAnimSequenceTransformProviderDataInstance>(Owner);
	Instance->SkinnedAsset = TargetSkinnedAsset;
	Instance->CachedOwnerComponent = Owner;
	Instance->Layers = PendingLayers;
	if (Instance->Layers.IsEmpty())
	{
		Instance->Layers.Add(FAnimSequenceTransformProviderLayer());
	}
	Instance->BlendSpaces = PendingBlendSpaces;
	Instance->MirrorDataTable = MirrorDataTable;
	Instance->bEnablePoseMirroring = bEnablePoseMirroring;
	Instance->bEnableBlendTracking = bEnableBlendTracking;
	Instance->bEnableRootMotion = bEnableRootMotion;
	Instance->BoundsQuality = BoundsQuality;

	for (int32 PendingIndex = 0; PendingIndex < PendingSequences.Num(); ++PendingIndex)
	{
		const FAnimSequenceTransformProviderSequence& Pending = PendingSequences[PendingIndex];
		const int32 SequenceIndex = Instance->AllocateSequenceAt(PendingIndex, Pending) ? PendingIndex : INDEX_NONE;
		if (SequenceIndex == INDEX_NONE)
		{
			OutErrors.Add(FText::Format(
				LOCTEXT("SequenceAllocationFailed", "Failed to allocate sequence '{0}'."),
				FText::FromString(Pending.Sequence->GetName())));
			return nullptr;
		}

		// Builder entries are declaration slots: blend spaces resolve against their indices.
		Instance->SequenceSlots.GetData(SequenceIndex).bUserAllocated = false;

		FAnimSequenceTransformProviderSequence& Entry = Instance->Sequences[SequenceIndex];
		Entry.PlayRate = Pending.PlayRate;
		Entry.Position = Pending.Position;
	}

	Instance->ConservativeBoundsSeed = TargetSkinnedAsset->GetBounds();
	const bool bMarkDirty = false;
	Instance->InitLayerPools(bMarkDirty);
	Instance->RebuildSequenceSlotSummary();
	return Instance;
}

#undef LOCTEXT_NAMESPACE