// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimSequenceTransformProviderData.h"
#include "Animation/AnimSequenceTrackRootMotion.h"
#include "Skinning/AnimSequenceTransformProviderCommon.h"
#include "SkinningSceneExtensionProxy.h"
#include "Components/InstancedSkinnedMeshComponent.h"
#include "GameFramework/Actor.h"
#include "Animation/SkeletonRemapping.h"
#include "Animation/SkeletonRemappingRegistry.h"
#include "Animation/AnimSequence.h"
#include "AnimSequenceBoundsSweep.h"
#include "Animation/Skeleton.h"
#include "Animation/BlendSpace.h"
#include "Animation/MirrorDataTable.h"
#include "SceneInterface.h"
#include "Engine/World.h"
#include "UObject/UObjectThreadContext.h"
#include "UObject/FortniteMainBranchObjectVersion.h"
#include "UObject/UE5MainStreamObjectVersion.h"
#include "UObject/ObjectSaveContext.h"
#include "ObjectCacheContext.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "RHIGlobals.h"
#include "Misc/DataValidation.h"
#include "Misc/MessageDialog.h"

#if WITH_EDITOR
#include "Animation/AnimBank.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#endif

#define LOCTEXT_NAMESPACE "AnimSequenceTransformProviderData"

///////////////////////////////////////////////////////////////////////////////////////////////////

static TAutoConsoleVariable<bool> CVarAnimSequenceTransformProviderBlending(
	TEXT("r.AnimSequenceTransformProvider.Blending"),
	true,
	TEXT(""),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

#if !UE_BUILD_SHIPPING
static TAutoConsoleVariable<bool> CVarAnimSequenceTransformProviderValidateBoundsParity(
	TEXT("r.AnimSequenceTransformProvider.ValidateBoundsParity"),
	false,
	TEXT("Development only. Instances fit the poses the parent has cooked bounds for on the GPU instead of using the cooked bounds, ")
	TEXT("and log a warning when a fit differs from the cooked sweep. Takes effect when instances are created or loaded."),
	ECVF_Default
);
#endif

namespace UE::AnimSequenceTransformProvider::Private
{
	static bool IsBoundsParityValidationEnabled()
	{
#if !UE_BUILD_SHIPPING
		return CVarAnimSequenceTransformProviderValidateBoundsParity.GetValueOnAnyThread();
#else
		return false;
#endif
	}

#if WITH_EDITOR
	/** Extent of the path the animated root travels over the whole sequence. Sampled across the sequence, not just at its ends, so paths that loop back still count. */
	static FBox ComputeRootTravel(const UAnimSequence& Sequence, int32 NumFrames)
	{
		// Validation cost stays bounded for long sequences; this only has to spot large travel.
		constexpr int32 MaxRootTravelSamples = 256;
		const int32 NumSamples = FMath::Clamp(NumFrames + 1, 2, MaxRootTravelSamples);
		const int32 NumIntervals = NumSamples > 1 ? NumSamples - 1 : 1;
		const double PlayLength = Sequence.GetPlayLength();

		FBox Travel(ForceInit);
		for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
		{
			const double Time = PlayLength * SampleIndex / NumIntervals;
			Travel += Sequence.ExtractRootTrackTransform(FAnimExtractContext(Time), nullptr).GetTranslation();
		}
		return Travel;
	}
#endif
}

///////////////////////////////////////////////////////////////////////////////////////////////////

void FAnimSequenceTrackPackedData::Serialize(FArchive& Ar)
{
	constexpr auto MakeBitMask = [](uint32 Bits) -> uint32 { return (Bits >= 32) ? 0xffffffffu : ((1u << Bits) - 1u); };

	constexpr uint32 SequenceIndexBits = 16;
	constexpr uint32 SequenceIndexMask = MakeBitMask(SequenceIndexBits);

	constexpr uint32 LoopModeShift = 20;
	constexpr uint32 LoopModeBits = 1;
	constexpr uint32 LoopModeMask = MakeBitMask(LoopModeBits);

	constexpr uint32 AutoPlayShift = LoopModeShift + LoopModeBits;
	constexpr uint32 AutoPlayBits = 1;
	constexpr uint32 AutoPlayMask = MakeBitMask(AutoPlayBits);

	constexpr uint32 BlendSpaceShift = AutoPlayShift + AutoPlayBits;
	constexpr uint32 BlendSpaceBits = 1;
	constexpr uint32 BlendSpaceMask = MakeBitMask(BlendSpaceBits);

	constexpr uint32 MirrorPoseShift = BlendSpaceShift + BlendSpaceBits;
	constexpr uint32 MirrorPoseBits = 1;
	constexpr uint32 MirrorPoseMask = MakeBitMask(MirrorPoseBits);

	constexpr uint32 RootMotionBlendShift = MirrorPoseShift + MirrorPoseBits;
	constexpr uint32 ManualRootMotionShift = RootMotionBlendShift + 1;
	static_assert(RootMotionBlendShift == 24 && ManualRootMotionShift == 25, "Serialized root motion bits moved");

	uint32 PackedBits;

	if (Ar.CustomVer(FFortniteMainBranchObjectVersion::GUID) >= FFortniteMainBranchObjectVersion::AnimSequenceTransformProviderLayers)
	{
		if (Ar.IsSaving())
		{
			PackedBits =
				(SequenceIndex & SequenceIndexMask)
				| ((LoopMode & LoopModeMask) << LoopModeShift)
				| ((bAutoPlay & AutoPlayMask) << AutoPlayShift)
				| ((bBlendSpace & BlendSpaceMask) << BlendSpaceShift)
				| ((bMirrorPose & MirrorPoseMask) << MirrorPoseShift)
				| ((RootMotionBlend & 1u) << RootMotionBlendShift)
				| ((ManualRootMotion & 1u) << ManualRootMotionShift);
		}

		Ar << PackedBits;

		if (Ar.IsLoading())
		{
			SequenceIndex = PackedBits & SequenceIndexMask;
			LoopMode = (PackedBits >> LoopModeShift) & LoopModeMask;
			bAutoPlay = (PackedBits >> AutoPlayShift) & AutoPlayMask;
			bBlendSpace = (PackedBits >> BlendSpaceShift) & BlendSpaceMask;
			bMirrorPose = (PackedBits >> MirrorPoseShift) & MirrorPoseMask;
			RootMotionBlend = (PackedBits >> RootMotionBlendShift) & 1u;
			ManualRootMotion = (PackedBits >> ManualRootMotionShift) & 1u;
			PatchFlags = static_cast<uint32>(EAnimSequenceTrackPatchFlags::Replace);
		}

		if (Ar.IsLoading() && bBlendSpace)
		{
			// Resolved samples are transient and rebuilt by SubmitChanges.
			FMemory::Memzero(&BlendSpace, sizeof(BlendSpace));
		}

		if (bBlendSpace)
		{
			Ar << BlendSpace.Position;
			Ar << BlendSpace.PlayRate.Encoded;
			Ar << BlendSpace.BlendPosition[0].Encoded;
			Ar << BlendSpace.BlendPosition[1].Encoded;
			Ar << BlendSpace.BlendSpaceIndex;
		}
		else if (bAutoPlay)
		{
			Ar << Auto.Position;
			Ar << Auto.PlayRate.Encoded;
		}
		else
		{
			Ar << Manual.Position;
		}

		Ar << BlendTime.Encoded;
		Ar << LayerWeight.Encoded;
	}
	else
	{
		Ar << PackedBits;
		SequenceIndex = PackedBits & SequenceIndexMask;
		LoopMode = (PackedBits >> LoopModeShift) & LoopModeMask;
		bAutoPlay = (PackedBits >> AutoPlayShift) & AutoPlayMask;
		bBlendSpace = 0;
		bMirrorPose = 0;
		RootMotionBlend = 0;
		ManualRootMotion = 0;
		PatchFlags = static_cast<uint32>(EAnimSequenceTrackPatchFlags::Replace);

		if (Ar.CustomVer(FFortniteMainBranchObjectVersion::GUID) >= FFortniteMainBranchObjectVersion::AnimSequenceTrackTimestamps)
		{
			if (bAutoPlay)
			{
				Ar << Auto.Position;
				float LegacyPlayRate;
				Ar << LegacyPlayRate;
				Auto.PlayRate = FFloat16(LegacyPlayRate);
				float LegacyBlendTime;
				Ar << LegacyBlendTime;
				BlendTime = FFloat16(LegacyBlendTime);
			}
			else
			{
				Ar << Manual.Position;
				float LegacyPreviousPosition;
				Ar << LegacyPreviousPosition; // Discard
			}
		}
		else
		{
			float Position;
			Ar << Position;

			if (bAutoPlay)
			{
				Auto.Position = Position;
				float LegacyPlayRate;
				Ar << LegacyPlayRate;
				Auto.PlayRate = FFloat16(LegacyPlayRate);
				float LegacyBlendTime;
				Ar << LegacyBlendTime;
				BlendTime = FFloat16(LegacyBlendTime);
			}
			else
			{
				Manual.Position = Position;
				float LegacyPreviousPosition;
				Ar << LegacyPreviousPosition; // Discard
			}
		}
	}
}

///////////////////////////////////////////////////////////////////////////////////////////////////

TOptional<FAnimSequenceTrackBlendState> UE::AnimSequenceTrack::MakeTransitionBlendState(
	const FAnimSequenceTrackPackedData& Request,
	const FAnimSequenceTrackPackedData* PreviousTarget,
	const FAnimSequenceTrackBlendState* PreviousBlendState,
	double AnchorTime,
	bool bBlendingEnabled)
{
	// A newly activated track has nothing displayed to blend from.
	if (!PreviousTarget)
	{
		return {};
	}

	const EAnimSequenceTrackPatchFlags Flags = Request.GetPatchFlags();
	const bool bReplace = EnumHasAnyFlags(Flags, EAnimSequenceTrackPatchFlags::Replace);
	const bool bInstant = !bReplace
		&& (Flags == EAnimSequenceTrackPatchFlags::None
			|| EnumHasAnyFlags(Flags, EAnimSequenceTrackPatchFlags::Position | EAnimSequenceTrackPatchFlags::LayerWeight | EAnimSequenceTrackPatchFlags::MirrorPose)
			|| (Request.IsBlendSpace() && EnumHasAnyFlags(Flags, EAnimSequenceTrackPatchFlags::LoopMode)));
	const bool bBlendRunning = PreviousBlendState
		&& GetBlendWeight(true, PreviousBlendState->StartTime, PreviousBlendState->Duration.GetFloat(), AnchorTime, false) < 1.0f;

	if (bReplace || (bInstant && !bBlendRunning))
	{
		FAnimSequenceTrackBlendState BlendState;
		BlendState.Source = *PreviousTarget;
		BlendState.StartTime = AnchorTime;
		BlendState.Duration = FFloat16((bReplace && bBlendingEnabled) ? FMath::Max(Request.GetBlendTime(), 0.0f) : 0.0f);
		return BlendState;
	}

	// A finished blend no longer shows its Source, so nothing needs it.
	if (!bBlendRunning)
	{
		return {};
	}

	FAnimSequenceTrackBlendState BlendState = *PreviousBlendState;
	BlendState.bHasPrevTarget = bInstant;
	if (bInstant)
	{
		BlendState.PrevTarget = *PreviousTarget;
	}

	if (EnumHasAnyFlags(Flags, EAnimSequenceTrackPatchFlags::PlayRate) && (BlendState.Source.IsAutoPlay() || BlendState.Source.IsBlendSpace()))
	{
		BlendState.Source.SetPlayRate(Request.GetPlayRate(), AnchorTime);
		BlendState.Source.ResetPatchFlags();
	}
	return BlendState;
}

static_assert(sizeof(FAnimSequenceTrackPackedData) == 40, "FAnimSequenceTrackPackedData size changed");
static_assert(sizeof(FAnimSequenceTrackRenderData) == 48, "FAnimSequenceTrackRenderData size changed");
static_assert(sizeof(FAnimSequenceTrackBlendState) == 96, "FAnimSequenceTrackBlendState size changed");

///////////////////////////////////////////////////////////////////////////////////////////////////

FAnimSequenceTransformProviderRenderData::~FAnimSequenceTransformProviderRenderData()
{
	check(ExtensionProxies.Num() == 0);
	check(ProviderProxies.Num() == 0);
}

void FAnimSequenceTransformProviderRenderData::InsertProxy(FInstancedSkinningSceneExtensionProxy* Proxy)
{
	ExtensionProxies.FindOrAdd(Proxy);
}

void FAnimSequenceTransformProviderRenderData::RemoveProxy(FInstancedSkinningSceneExtensionProxy* Proxy)
{
	ExtensionProxies.Remove(Proxy);
}

void FAnimSequenceTransformProviderRenderData::InsertProviderProxy(FAnimSequenceTransformProviderProxy* Proxy)
{
	ProviderProxies.FindOrAdd(Proxy);
}

void FAnimSequenceTransformProviderRenderData::RemoveProviderProxy(FAnimSequenceTransformProviderProxy* Proxy)
{
	ProviderProxies.Remove(Proxy);
}

void FAnimSequenceTransformProviderRenderData::PatchSequenceSlots(
	const FAnimSequenceSlotPool::FPatch& Patch,
	TConstArrayView<FAnimSequenceTransformProviderRenderSequence> Entries)
{
	check(Entries.Num() == Patch.ActivateOps.Num());

	for (FAnimSequenceTransformProviderProxy* Proxy : ProviderProxies)
	{
		Proxy->ApplySlotPatch(Patch, Entries);
	}
}

void FAnimSequenceTransformProviderRenderData::Patch(TArray<FAnimSequenceTrackPool::FPatch>&& InPatches, TArray<FAnimSequenceTransformProviderRenderLayer>&& InLayers, double AnchorTime)
{
	check(!InLayers.IsEmpty());
	check(InPatches.Num() == InLayers.Num());
	check(InLayers.Num() <= ASTP_MAX_ANIM_SEQUENCE_LAYERS);
	Layers.SetNum(InLayers.Num());
	MeshSpaceMask = 0;
	LayerModeMask = 0;

	for (int32 LayerIndex = 0; LayerIndex < Layers.Num(); LayerIndex++)
	{
		Layers[LayerIndex].Layer  = InLayers[LayerIndex].Layer;
		Layers[LayerIndex].Weight = InLayers[LayerIndex].Weight;

		if (Layers[LayerIndex].Layer.bMeshSpaceRotation)
		{
			MeshSpaceMask |= (1u << LayerIndex);
		}

		const uint32 Mode = Layers[LayerIndex].Layer.BlendMode == EAnimSequenceTransformProviderLayerBlendMode::Additive ? ASTP_LAYER_MODE_ADDITIVE : ASTP_LAYER_MODE_OVERRIDE;
		LayerModeMask |= (Mode << (LayerIndex * ASTP_LAYER_MODE_BITS_PER_LAYER));
	}

	if (InPatches[0].GetNumTracks() != Layers[0].Tracks.GetNumTracks())
	{
		for (FInstancedSkinningSceneExtensionProxy* Proxy : ExtensionProxies)
		{
			Proxy->SetUniqueAnimationCount(InPatches[0].GetNumTracks());
		}
	}

	const bool bBlendingEnabled = CVarAnimSequenceTransformProviderBlending.GetValueOnAnyThread();

	for (int32 LayerIndex = 0; LayerIndex < InPatches.Num(); LayerIndex++)
	{
		if (InPatches[LayerIndex].GetNumTracks() > 0)
		{
			Layers[LayerIndex].Tracks.Patch<FAnimSequenceTrackPackedData>(MoveTemp(InPatches[LayerIndex]),
				[this, LayerIndex, AnchorTime, bBlendingEnabled](FAnimSequenceTrackRenderData& Track, const FAnimSequenceTrackPackedData& Request, bool bWasActive, int32 TrackIndex)
				{
					PatchTrack(LayerIndex, TrackIndex, Track, Request, AnchorTime, bWasActive, bBlendingEnabled);
				},
				[this](FAnimSequenceTrackRenderData& Track, int32 TrackIndex)
				{
					FreeBlendState(Track);
				});
		}
	}
}

void FAnimSequenceTransformProviderRenderData::PatchTrack(int32 LayerIndex, int32 TrackIndex, FAnimSequenceTrackRenderData& Track, const FAnimSequenceTrackPackedData& Request, double AnchorTime, bool bWasActive, bool bBlendingEnabled)
{
	// An inactive slot may still hold data from its previous occupant; deactivation already freed its blend.
	if (!bWasActive)
	{
		Track.BlendStateIndex = FAnimSequenceTrackRenderData::NoBlendState;
	}

	const TOptional<FAnimSequenceTrackBlendState> TransitionBlendState = UE::AnimSequenceTrack::MakeTransitionBlendState(
		Request,
		bWasActive ? &Track.Target : nullptr,
		FindBlendState(Track),
		AnchorTime,
		bBlendingEnabled);

	if (TransitionBlendState)
	{
		if (Track.BlendStateIndex == FAnimSequenceTrackRenderData::NoBlendState)
		{
			Track.BlendStateIndex = static_cast<uint32>(BlendStates.Add(FAnimSequenceTrackBlendState()));
		}

		FAnimSequenceTrackBlendState& BlendState = BlendStates[Track.BlendStateIndex];
		BlendState = *TransitionBlendState;
		BlendState.TrackIndex = static_cast<uint32>(TrackIndex);
		BlendState.LayerIndex = static_cast<uint8>(LayerIndex);
	}
	else
	{
		FreeBlendState(Track);
	}

	// Only the first patch in a window sees the displayed pose; after a second one it is unknown.
	const uint32 Window = EvaluationWindow + 1;
	Track.bNoPreviousPose = Track.PatchWindow == Window || !bWasActive;
	Track.Target = Request;
	Track.Target.ResetPatchFlags();
	Track.PatchWindow = Window;
	bPatchedSinceEvaluation = true;
}

void FAnimSequenceTransformProviderRenderData::FreeBlendState(FAnimSequenceTrackRenderData& Track)
{
	if (Track.BlendStateIndex != FAnimSequenceTrackRenderData::NoBlendState)
	{
		BlendStates.RemoveAt(Track.BlendStateIndex);
		Track.BlendStateIndex = FAnimSequenceTrackRenderData::NoBlendState;
	}
}

void FAnimSequenceTransformProviderRenderData::RetireBlendStates(double PreviousTime)
{
	for (auto It = BlendStates.CreateIterator(); It; ++It)
	{
		const FAnimSequenceTrackBlendState& BlendState = *It;

		// Blend states of removed layers or of tracks dropped by a shrinking pool have no owner left to clear.
		FAnimSequenceTrackRenderData* Owner = nullptr;
		if (Layers.IsValidIndex(BlendState.LayerIndex) && Layers[BlendState.LayerIndex].Tracks.IsActiveIndex(BlendState.TrackIndex))
		{
			FAnimSequenceTrackRenderData& Track = Layers[BlendState.LayerIndex].Tracks.GetData(BlendState.TrackIndex);
			Owner = Track.BlendStateIndex == static_cast<uint32>(It.GetIndex()) ? &Track : nullptr;
		}

		if (!Owner || UE::AnimSequenceTrack::IsBlendExpired(BlendState.StartTime, BlendState.Duration.GetFloat(), PreviousTime))
		{
			if (Owner)
			{
				Owner->BlendStateIndex = FAnimSequenceTrackRenderData::NoBlendState;
			}
			It.RemoveCurrent();
		}
	}
}

const FAnimSequenceTrackBlendState* FAnimSequenceTransformProviderRenderData::FindBlendFromSequence(int32 SequenceIndex, uint64 FrameNumber) const
{
	const FEvaluationStep Step = GetEvaluationStep(FrameNumber);

	for (const FAnimSequenceTrackBlendState& BlendState : BlendStates)
	{
		const FAnimSequenceTrackPackedData& Source = BlendState.Source;
		bool bPlaysSequence = false;
		if (Source.IsBlendSpace())
		{
			for (uint32 SampleIndex = 0; SampleIndex < Source.GetNumSamples(); ++SampleIndex)
			{
				bPlaysSequence |= Source.GetSampleSequenceIndex(SampleIndex) == SequenceIndex;
			}
		}
		else
		{
			bPlaysSequence = Source.GetSequenceIndex() == SequenceIndex;
		}

		if (!bPlaysSequence)
		{
			continue;
		}

		const bool bHasOwner = Layers.IsValidIndex(BlendState.LayerIndex) && Layers[BlendState.LayerIndex].Tracks.IsActiveIndex(BlendState.TrackIndex);
		if (!bHasOwner)
		{
			continue;
		}

		const FAnimSequenceTrackRenderData& Track = Layers[BlendState.LayerIndex].Tracks.GetData(BlendState.TrackIndex);
		if (FindBlendState(Track) != &BlendState)
		{
			continue;
		}

		// A new frame is evaluated no earlier than EvaluationTime, and blend weights only grow with time.
		const float Duration = BlendState.Duration.GetFloat();
		const bool bHasSource = true;
		const bool bCurrentBeforePatch = false;
		const bool bPreviousBeforePatch = Track.PatchWindow == Step.Window;
		const bool bReadsCurrent = UE::AnimSequenceTrack::GetBlendWeight(bHasSource, BlendState.StartTime, Duration, EvaluationTime, bCurrentBeforePatch) < 1.0f;
		const bool bReadsPrevious = HasPreviousPose(BlendState.TrackIndex, Step.Window, Step.PreviousTime)
			&& UE::AnimSequenceTrack::GetBlendWeight(bHasSource, BlendState.StartTime, Duration, Step.PreviousTime, bPreviousBeforePatch) < 1.0f;

		if (bReadsCurrent || bReadsPrevious)
		{
			return &BlendState;
		}
	}

	return nullptr;
}


///////////////////////////////////////////////////////////////////////////////////////////////////

namespace UE::Anim::Private
{

static EAnimSequenceBoundsQuality ResolveSupportedBoundsQuality(const FInstancedSkinningSceneExtensionProxy* SceneExtensionProxy, EAnimSequenceBoundsQuality RequestedQuality)
{
	if (RequestedQuality == EAnimSequenceBoundsQuality::Conservative)
	{
		return RequestedQuality;
	}

	const FSkeletalMeshObject* MeshObject = SceneExtensionProxy ? SceneExtensionProxy->GetMeshObject() : nullptr;
	if (MeshObject && MeshObject->GetFeatureLevel() >= ERHIFeatureLevel::SM5)
	{
		return RequestedQuality;
	}

	return EAnimSequenceBoundsQuality::Conservative;
}

} // namespace UE::Anim::Private

TConstArrayView<FBoneIndexType> UE::AnimSequenceTransformProvider::GatherLODBones(
	const USkinnedAsset& SkinnedAsset,
	const FSkeletalMeshLODRenderData& LODRenderData,
	bool bIncludeSocketBones,
	const FAnimSequenceMirrorSnapshot& MirrorSnapshot,
	TArray<FBoneIndexType>& Scratch)
{
	const TConstArrayView<FBoneIndexType> RequiredBones = LODRenderData.RequiredBones;
	const USkeleton* Skeleton = SkinnedAsset.GetSkeleton();
	const bool bIncludeMirrorPartners = MirrorSnapshot.IsValid() && Skeleton;
	if (!bIncludeSocketBones && !bIncludeMirrorPartners)
	{
		return RequiredBones;
	}

	const FReferenceSkeleton& MeshRefSkeleton = SkinnedAsset.GetRefSkeleton();
	TBitArray<TInlineAllocator<32>> BoneMask(false, MeshRefSkeleton.GetNum());
	for (const FBoneIndexType BoneIndex : RequiredBones)
	{
		BoneMask[BoneIndex] = true;
	}

	// Required bones already include their parents, so walking up stops at the first bone that is present.
	TArray<FBoneIndexType, TInlineAllocator<64>> AddedBones;
	const auto AddBone = [&BoneMask, &AddedBones, &MeshRefSkeleton](int32 BoneIndex)
	{
		while (BoneIndex != INDEX_NONE && !BoneMask[BoneIndex])
		{
			BoneMask[BoneIndex] = true;
			AddedBones.Add(static_cast<FBoneIndexType>(BoneIndex));
			BoneIndex = MeshRefSkeleton.GetParentIndex(BoneIndex);
		}
	};

	if (bIncludeSocketBones)
	{
		TArray<FBoneIndexType> SocketBones;
		FSkinningSceneExtensionProxy::GetSocketBoneIndices(&SkinnedAsset, SocketBones);
		for (const FBoneIndexType BoneIndex : SocketBones)
		{
			AddBone(BoneIndex);
		}
	}

	if (bIncludeMirrorPartners)
	{
		// Mirroring a bone evaluates its partner's animation, so partners must be evaluated too.
		const FReferenceSkeleton& SkeletonRefSkeleton = Skeleton->GetReferenceSkeleton();
		const auto AddPartner = [&](FBoneIndexType BoneIndex)
		{
			const int32 PartnerMeshIndex = MirrorSnapshot.FindMirrorMeshBone(MeshRefSkeleton, SkeletonRefSkeleton, BoneIndex);
			if (PartnerMeshIndex != INDEX_NONE)
			{
				AddBone(PartnerMeshIndex);
			}
		};

		for (const FBoneIndexType BoneIndex : RequiredBones)
		{
			AddPartner(BoneIndex);
		}

		// Added bones grow while iterating so socket parents and partner chains also get partners.
		for (int32 AddedIndex = 0; AddedIndex < AddedBones.Num(); ++AddedIndex)
		{
			AddPartner(AddedBones[AddedIndex]);
		}
	}

	if (AddedBones.IsEmpty())
	{
		return RequiredBones;
	}

	Scratch.Reset(RequiredBones.Num() + AddedBones.Num());
	Scratch.Append(RequiredBones);
	Scratch.Append(AddedBones);
	Scratch.Sort();
	return Scratch;
}

void UE::AnimSequenceTransformProvider::GetRegisteredLODRange(
	const USkinnedAsset& SkinnedAsset,
	const FSkeletalMeshRenderData& RenderData,
	bool bIsNaniteMesh,
	int32& OutMinLODIndex,
	int32& OutEndLODIndex)
{
	OutMinLODIndex = bIsNaniteMesh ? 0 : SkinnedAsset.GetMinLodIdx();
	OutEndLODIndex = bIsNaniteMesh ? 1 : RenderData.LODRenderData.Num();
}

int32 UE::AnimSequenceTransformProvider::GetMaxBonesPerGroup(EShaderPlatform ShaderPlatform, bool bMeshSpaceLayers)
{
	const int32 MaxBones = bMeshSpaceLayers ? ASTP_MAX_BONES_PER_GROUP_MESHSPACE : ASTP_MAX_BONES_PER_GROUP;
	// A 1024-bone group takes all 32 KB of workgroup storage and 1024 invocations, the upper end of what web adapters offer
	return IsWebGPUShaderPlatform(ShaderPlatform) ? FMath::Min(MaxBones, 512) : MaxBones;
}

int32 UE::AnimSequenceTransformProvider::GetRuntimeMaxBonesPerGroup(bool bMeshSpaceLayers)
{
	int32 MaxBones = GetMaxBonesPerGroup(GMaxRHIShaderPlatform, bMeshSpaceLayers);
	if (IsWebGPUShaderPlatform(GMaxRHIShaderPlatform) && GMaxWorkGroupInvocations > 0)
	{
		// The WebGPU RHI sets GMaxWorkGroupInvocations from the device's maxComputeInvocationsPerWorkgroup at RHI init, before
		// any proxy is created. A group is a power of two of at least the LOD's bone count, so round the limit down
		// (a device under 512 keeps the 256-bone groups and rejects larger LODs)
		MaxBones = FMath::Min(MaxBones, int32(1u << FMath::FloorLog2(uint32(GMaxWorkGroupInvocations))));
	}
	return MaxBones;
}

FAnimSequenceTransformProviderProxy::FAnimSequenceTransformProviderProxy(TConstArrayView<FAnimSequenceTransformProviderRenderSequence> InSequences, FInstancedSkinningSceneExtensionProxy* InSceneExtensionProxy, FAnimSequenceMirrorSnapshot&& InMirrorSnapshot, bool bInEnablePoseMirroring, EAnimSequenceBoundsQuality InBoundsQuality, UAnimSequenceTransformProviderDataInstance* InBoundsOwner)
	: Sequences(InSequences)
	, RenderData(new FAnimSequenceTransformProviderRenderData())
	, SceneExtensionProxy(InSceneExtensionProxy)
	, MirrorSnapshot(MoveTemp(InMirrorSnapshot))
	, bEnablePoseMirroring(bInEnablePoseMirroring)
	, bOwnsRenderData(true)
	, BoundsQuality(UE::Anim::Private::ResolveSupportedBoundsQuality(InSceneExtensionProxy, InBoundsQuality))
	, BoundsOwner(InBoundsOwner)
{
	FAnimSequenceTransformProviderRenderLayer& BaseLayer = RenderData->Layers.Emplace_GetRef();
	BaseLayer.Tracks.Reserve(Sequences.Num());

	for (int32 SequenceIndex = 0; SequenceIndex < Sequences.Num(); ++SequenceIndex)
	{
		const FAnimSequenceTransformProviderRenderSequence& Sequence = Sequences[SequenceIndex];

		FAnimSequenceTrackAutoPlayData Data;
		Data.SequenceIndex = SequenceIndex;
		Data.Position = Sequence.Position;
		Data.PlayRate = Sequence.PlayRate;

		BaseLayer.Tracks.AllocateTrack(FAnimSequenceTrackRenderData(FAnimSequenceTrackPackedData::Pack(Data, 0.0)));
	}
}

FAnimSequenceTransformProviderProxy::FAnimSequenceTransformProviderProxy(TConstArrayView<FAnimSequenceTransformProviderRenderSequence> InSequences, FInstancedSkinningSceneExtensionProxy* InSceneExtensionProxy, FAnimSequenceTransformProviderRenderData& InRenderData, FAnimSequenceMirrorSnapshot&& InMirrorSnapshot, bool bInEnablePoseMirroring, EAnimSequenceBoundsQuality InBoundsQuality, UAnimSequenceTransformProviderDataInstance* InBoundsOwner)
	: Sequences(InSequences)
	, RenderData(&InRenderData)
	, SceneExtensionProxy(InSceneExtensionProxy)
	, MirrorSnapshot(MoveTemp(InMirrorSnapshot))
	, bEnablePoseMirroring(bInEnablePoseMirroring)
	, BoundsQuality(UE::Anim::Private::ResolveSupportedBoundsQuality(InSceneExtensionProxy, InBoundsQuality))
	, BoundsOwner(InBoundsOwner)
{
}

FAnimSequenceTransformProviderProxy::~FAnimSequenceTransformProviderProxy()
{
	if (RenderData)
	{
		RenderData->RemoveProviderProxy(this);
	}

	if (bOwnsRenderData)
	{
		delete RenderData;
	}
}

void FAnimSequenceTransformProviderProxy::ApplySlotPatch(
	const FAnimSequenceSlotPool::FPatch& Patch,
	TConstArrayView<FAnimSequenceTransformProviderRenderSequence> Entries)
{
	check(IsInRenderingThread());
	check(Entries.Num() == Patch.ActivateOps.Num());

	for (const FAnimSequenceSlotPool::FPatch::FDeactivateOp& Op : Patch.DeactivateOps)
	{
		const int32 SlotIndex = static_cast<int32>(Op.Index);
		if (!Sequences.IsValidIndex(SlotIndex))
		{
			continue;
		}

		if (AnimSequenceTransformProvider)
		{
			AnimSequenceTransformProvider->UnregisterProxySequence(this, SlotIndex);
		}

		Sequences[SlotIndex] = FAnimSequenceTransformProviderRenderSequence();
	}

	for (int32 ActivateIndex = 0; ActivateIndex < Patch.ActivateOps.Num(); ++ActivateIndex)
	{
		const FAnimSequenceSlotPool::FPatch::FActivateOp& Op = Patch.ActivateOps[ActivateIndex];
		const int32 SlotIndex = static_cast<int32>(Op.Index);
		if (Sequences.Num() <= SlotIndex)
		{
			Sequences.SetNum(SlotIndex + 1);
		}

		if (Sequences[SlotIndex].Sequence && AnimSequenceTransformProvider)
		{
			AnimSequenceTransformProvider->UnregisterProxySequence(this, SlotIndex);
		}

		Sequences[SlotIndex] = Entries[ActivateIndex];
		if (Sequences[SlotIndex].Sequence && AnimSequenceTransformProvider)
		{
			AnimSequenceTransformProvider->RegisterProxySequence(this, SlotIndex);
		}
	}
}

void FAnimSequenceTransformProviderProxy::CreateRenderThreadResources(FSceneInterface& Scene, FRHICommandListBase& RHICmdList)
{
	if (RenderData)
	{
		RenderData->InsertProxy(SceneExtensionProxy);
		RenderData->InsertProviderProxy(this);
	}

	AnimSequenceTransformProvider = Scene.GetAnimSequenceTransformProvider();

	if (AnimSequenceTransformProvider)
	{
		AnimSequenceTransformProvider->RegisterProxy(this);
	}
}

void FAnimSequenceTransformProviderProxy::DestroyRenderThreadResources()
{
	if (RenderData)
	{
		RenderData->RemoveProviderProxy(this);
		RenderData->RemoveProxy(SceneExtensionProxy);
	}

	if (AnimSequenceTransformProvider)
	{
		AnimSequenceTransformProvider->UnregisterProxy(this);
		AnimSequenceTransformProvider = nullptr;
	}
}

///////////////////////////////////////////////////////////////////////////////////////////////////

bool UAnimSequenceTransformProviderData::IsSequenceValid(int32 SequenceIndex) const
{
	return Sequences.IsValidIndex(SequenceIndex);
}

bool UAnimSequenceTransformProviderData::IsSequenceSlotActive(int32 SequenceIndex) const
{
	return IsSequenceValid(SequenceIndex);
}

TArray<FAnimSequenceTransformProviderRenderSequence> UAnimSequenceTransformProviderData::BuildRenderSequences() const
{
	TArray<FAnimSequenceTransformProviderRenderSequence> Entries;
	Entries.Reserve(Sequences.Num());
	for (int32 SequenceIndex = 0; SequenceIndex < Sequences.Num(); ++SequenceIndex)
	{
		const FAnimSequenceTransformProviderSequence& Entry = Sequences[SequenceIndex];
		FAnimSequenceTransformProviderRenderSequence& Out = Entries.AddDefaulted_GetRef();
		Out.Sequence = Entry.Sequence;
		Out.PlayRate = Entry.PlayRate;
		Out.Position = Entry.Position;
		Out.RootMotionMode = Entry.RootMotionMode;
		Out.bMirrored = Entry.bMirrored;
		Out.Bounds = CachedData.SequenceBounds.IsValidIndex(SequenceIndex) ? CachedData.SequenceBounds[SequenceIndex] : FBoxSphereBounds(ForceInit);
		Out.bBoundsExact = Out.Bounds.SphereRadius > 0.0f;
		Out.BoundsRevision = BoundsRevision;
	}
	return Entries;
}

bool UAnimSequenceTransformProviderData::HasAnySequences() const
{
	return !Sequences.IsEmpty();
}

bool UAnimSequenceTransformProviderData::AreBlendSpaceMirrorsCompatible() const
{
	for (const FAnimSequenceTransformProviderBlendSpace& BlendSpaceEntry : BlendSpaces)
	{
		const UBlendSpace* BlendSpace = BlendSpaceEntry.BlendSpace;
		if (!BlendSpace)
		{
			continue;
		}

		for (const FBlendSample& Sample : BlendSpace->GetBlendSamples())
		{
			if (Sample.bMirror && (!MirrorDataTable || BlendSpace->GetMirrorDataTable() != MirrorDataTable))
			{
				return false;
			}
		}
	}

	return true;
}

bool UAnimSequenceTransformProviderData::IsEnabled() const
{
	if (!HasAnySequences())
	{
		return false;
	}

	for (int32 SequenceIndex = 0; SequenceIndex < Sequences.Num(); ++SequenceIndex)
	{
		if (!IsSequenceValid(SequenceIndex))
		{
			continue;
		}

		const FAnimSequenceTransformProviderSequence& Entry = Sequences[SequenceIndex];
		if (Entry.Sequence == nullptr)
		{
			return false;
		}
	}

	return true;
}

const FGuid& UAnimSequenceTransformProviderData::GetTransformProviderID() const
{
	static FGuid AnimSequenceProviderId(ANIM_SEQUENCE_GPU_TRANSFORM_PROVIDER_GUID);
	return AnimSequenceProviderId;
}

uint32 UAnimSequenceTransformProviderData::GetUniqueAnimationCount(const USkinnedAsset* /*SkinnedAsset*/) const
{
	return Sequences.Num();
}

bool UAnimSequenceTransformProviderData::UsesSkeletonBatching() const
{
	return false;
}

bool UAnimSequenceTransformProviderData::HasAnimationBounds() const
{
	return CachedData.ConservativeBounds.SphereRadius > 0.0f;
}

bool UAnimSequenceTransformProviderData::GetAnimationBounds(uint32 AnimationIndex, FRenderBounds& OutBounds) const
{
	if (CachedData.ConservativeBounds.SphereRadius > 0.0f)
	{
		OutBounds = CachedData.ConservativeBounds;
		return true;
	}
	return false;
}

bool UAnimSequenceTransformProviderData::HasDynamicInstanceBounds() const
{
	return BoundsQuality != EAnimSequenceBoundsQuality::Conservative;
}

bool UAnimSequenceTransformProviderData::IsCompiling() const
{
#if WITH_EDITOR
	return CacheTasksByKeyHash.Num() > 0;
#else
	return false;
#endif
}

uint32 UAnimSequenceTransformProviderData::GetSkinningDataOffset(int32 InstanceIndex, const FTransform& ComponentTransform, const FSkinnedMeshInstanceData& InstanceData) const
{
	const uint32 AnimationIndex = InstanceData.AnimationIndex;
	if (AnimationIndex < uint32(Sequences.Num()))
	{
		return AnimationIndex * 2u;
	}

	return 0u;
}

void UAnimSequenceTransformProviderData::BeginDestroy()
{
	DestroyFence.BeginFence();
	Super::BeginDestroy();
}

bool UAnimSequenceTransformProviderData::IsReadyForFinishDestroy()
{
	if (!Super::IsReadyForFinishDestroy())
	{
		return false;
	}

#if WITH_EDITOR
	if (!TryCancelAsyncTasks())
	{
		return false;
	}
#endif

	return DestroyFence.IsFenceComplete();
}

bool UAnimSequenceTransformProviderData::IsValidFor(FInstancedSkinningSceneExtensionProxy* ExtensionProxy, const FAnimSequenceMirrorSnapshot& MirrorSnapshot) const
{
	if (!HasAnySequences())
	{
		UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: provider '%ls' has no playable sequences.", *GetPathName());
		return false;
	}

	if (!SkinnedAsset || !ExtensionProxy->GetSkinnedAsset())
	{
		UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: null skinned asset for provider '%ls'", *GetPathName());
		return false;
	}

	if (!AreBlendSpaceMirrorsCompatible())
	{
		UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: provider '%ls' has mirrored Blend Space samples whose mirror table does not match the provider mirror table.", *GetPathName());
		return false;
	}

	if (SkinnedAsset != ExtensionProxy->GetSkinnedAsset())
	{
		UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: SkinnedAsset '%ls' in provider '%ls' doesn't match SkinnedAsset on InstancedSkinnedMesh: '%ls'",
			*SkinnedAsset->GetPathName(), *GetPathName(), *ExtensionProxy->GetSkinnedAsset()->GetPathName());
		return false;
	}

	const FSkeletalMeshRenderData* RenderData = SkinnedAsset->GetResourceForRendering();
	if (!RenderData || !RenderData->HasUnifiedBoneMap())
	{
		UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: SkinnedAsset '%ls' in provider '%ls' requires 'Optimize for Instancing' enabled on the skeletal mesh in the build settings.",
			*SkinnedAsset->GetPathName(), *GetPathName());
		return false;
	}

	// Nanite skeletal meshes always render from clusters built against LOD 0's bone set.
	// ASTP must source bone metadata from LOD 0 to match those clusters — if LOD 0's render
	// data is unavailable (e.g., MinLodLevel > 0 stripped it out), we cannot register.
	const FSkeletalMeshObject* MeshObject = ExtensionProxy->GetMeshObject();
	if (MeshObject && MeshObject->IsNaniteMesh())
	{
		if (!RenderData->LODRenderData.IsValidIndex(0) || RenderData->LODRenderData[0].RequiredBones.IsEmpty())
		{
			UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: Nanite skinned asset '%ls' in provider '%ls' is missing LOD 0 render data. Nanite ASTP requires LOD 0 to be loaded (set MinLodLevel = 0).",
				*SkinnedAsset->GetPathName(), *GetPathName());
			return false;
		}
	}

	const bool bHasMeshSpaceLayer = Layers.ContainsByPredicate([](const FAnimSequenceTransformProviderLayer& Layer) { return Layer.bMeshSpaceRotation; });
	const int32 MaxBonesPerGroup = UE::AnimSequenceTransformProvider::GetRuntimeMaxBonesPerGroup(bHasMeshSpaceLayer);
	// Checks the LOD range the renderer registers, with the same bone set it evaluates.
	const bool bIsNaniteMesh = MeshObject && MeshObject->IsNaniteMesh();
	int32 MinLODIndex = 0;
	int32 NumLODs = 0;
	UE::AnimSequenceTransformProvider::GetRegisteredLODRange(*SkinnedAsset, *RenderData, bIsNaniteMesh, MinLODIndex, NumLODs);
	const bool bIncludeSocketBones = ExtensionProxy->HasSocketsInBoneMap();

	TArray<FBoneIndexType> LODBonesScratch;
	for (int32 LODIndex = MinLODIndex; LODIndex < NumLODs; ++LODIndex)
	{
		const int32 NumLODBones = UE::AnimSequenceTransformProvider::GatherLODBones(*SkinnedAsset, RenderData->LODRenderData[LODIndex], bIncludeSocketBones, MirrorSnapshot, LODBonesScratch).Num();
		if (NumLODBones > MaxBonesPerGroup)
		{
			UE_LOGF(LogAnimation, Error, "AnimSequenceTransformProvider: SkinnedAsset '%ls' in provider '%ls' LOD %d evaluates %d bones including sockets and mirror partners, which exceeds the maximum of %d%ls.",
				*SkinnedAsset->GetPathName(), *GetPathName(), LODIndex, NumLODBones, MaxBonesPerGroup,
				bHasMeshSpaceLayer ? TEXT(" (reduced due to mesh-space rotation layer)") : TEXT(""));
			return false;
		}
	}

	for (int32 SequenceIndex = 0; SequenceIndex < Sequences.Num(); ++SequenceIndex)
	{
		if (!IsSequenceSlotActive(SequenceIndex))
		{
			continue;
		}

		const FAnimSequenceTransformProviderSequence& Entry = Sequences[SequenceIndex];
		if (Entry.Sequence == nullptr)
		{
			UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: Invalid null sequence in provider '%ls' for skinned asset '%ls'",
				*GetPathName(),
				*SkinnedAsset->GetPathName());
			return false;
		}

		const USkeleton* SourceSkeleton = Entry.Sequence->GetSkeleton();
		const USkeleton* TargetSkeleton = SkinnedAsset->GetSkeleton();

		if (SourceSkeleton == nullptr)
		{
			UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: Sequence '%ls' has no skeleton, cannot use with skinned asset '%ls'",
				*Entry.Sequence->GetPathName(),
				*SkinnedAsset->GetPathName());
			return false;
		}

		if (TargetSkeleton == nullptr)
		{
			UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: Skinned asset '%ls' has no skeleton, cannot use with sequence '%ls'",
				*SkinnedAsset->GetPathName(),
				*Entry.Sequence->GetPathName());
			return false;
		}

		if (SourceSkeleton != TargetSkeleton)
		{
			const FSkeletonRemapping& SkeletonRemapping = UE::Anim::FSkeletonRemappingRegistry::Get().GetRemapping(SourceSkeleton, TargetSkeleton);

			if (!SkeletonRemapping.IsValid())
			{
				UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: Incompatible skeletons: sequence '%ls' uses skeleton '%ls', but skinned asset '%ls' uses skeleton '%ls' with no valid remapping",
					*Entry.Sequence->GetPathName(),
					*SourceSkeleton->GetPathName(),
					*SkinnedAsset->GetPathName(),
					*TargetSkeleton->GetPathName());
				return false;
			}
		}
	}

	return true;
}

FTransformProviderRenderProxy* UAnimSequenceTransformProviderData::CreateRenderProxy(FInstancedSkinningSceneExtensionProxy* SceneExtensionProxy) const
{
	FAnimSequenceMirrorSnapshot MirrorSnapshot = FAnimSequenceMirrorSnapshot::Build(MirrorDataTable, SceneExtensionProxy->GetSkinnedAsset());
	if (IsValidFor(SceneExtensionProxy, MirrorSnapshot))
	{
		return new FAnimSequenceTransformProviderProxy(BuildRenderSequences(), SceneExtensionProxy, MoveTemp(MirrorSnapshot), bEnablePoseMirroring, BoundsQuality, nullptr);
	}
	return nullptr;
}

float UAnimSequenceTransformProviderData::GetSequencePlayLength(int32 SequenceIndex) const
{
	if (Sequences.IsValidIndex(SequenceIndex) && Sequences[SequenceIndex].Sequence)
	{
		return Sequences[SequenceIndex].Sequence->GetPlayLength();
	}
	return 0.0f;
}

namespace AnimSequenceTrackTime
{
	float GetTimeScale()
	{
		static const auto* CVar = IConsoleManager::Get().FindTConsoleVariableDataFloat(TEXT("r.AnimSequenceTransformProvider.TimeScale"));
		return CVar ? CVar->GetValueOnAnyThread() : 1.0f;
	}

	double GetTime(UWorld* World)
	{
		return World ? World->GetTimeSeconds() * GetTimeScale() : FGameTime::GetTimeSinceAppStart().GetWorldTimeSeconds();
	}

	// Matches the renderer's previous frame time, which reads the same world clock (paused frames repeat it). Time and
	// delta are read together so both describe the same world tick. This assumes the world has already ticked this frame:
	// changes made before the tick (e.g. from Slate input) take effect one frame early. Likewise IsPaused() is read now,
	// not when the tick ran, so pausing or unpausing after the tick offsets later changes that frame by one delta.
	double GetPreviousTime(UWorld* World)
	{
		if (!World)
		{
			const FGameTime AppTime = FGameTime::GetTimeSinceAppStart();
			return AppTime.GetWorldTimeSeconds() - AppTime.GetDeltaWorldTimeSeconds();
		}

		const double DeltaSeconds = World->IsPaused() ? 0.0 : static_cast<double>(World->GetDeltaSeconds());
		return (World->GetTimeSeconds() - DeltaSeconds) * GetTimeScale();
	}
}

double UAnimSequenceTransformProviderData::GetWorldTime() const
{
#if WITH_ENGINE
	return AnimSequenceTrackTime::GetTime(GetWorld());
#else
	return 0.0;
#endif
}

double UAnimSequenceTransformProviderData::GetPreviousWorldTime() const
{
#if WITH_ENGINE
	return AnimSequenceTrackTime::GetPreviousTime(GetWorld());
#else
	return 0.0;
#endif
}

UTransformProviderData* UAnimSequenceTransformProviderData::GetRootTransformProvider()
{
	return this;
}

#if WITH_EDITOR
void UAnimSequenceTransformProviderData::ForEachReferencingProvider(
	TFunctionRef<bool(const UAnimSequenceTransformProviderData*)> Predicate,
	TFunctionRef<void(UAnimSequenceTransformProviderData*)> Action,
	EPropertyChangeType::Type ChangeType)
{
	// Gather before mutating. Retriggering the cook resolves the sequence key material, which can
	// load anim sequences, and creating objects while iterating the object array is not safe.
	TArray<UAnimSequenceTransformProviderData*> Providers;
	ForEachObjectOfClass(UAnimSequenceTransformProviderData::StaticClass(), [&Predicate, &Providers](UObject* Obj)
	{
		UAnimSequenceTransformProviderData* Provider = CastChecked<UAnimSequenceTransformProviderData>(Obj);
		if (Predicate(Provider))
		{
			Providers.Add(Provider);
		}
	});

	for (UAnimSequenceTransformProviderData* Provider : Providers)
	{
		Action(Provider);

		// The action mutates the data the derived data key is built from, so the cook has to be retriggered.
		Provider->CookedPlatformKeyHashes.Reset();
		Provider->BeginCacheDerivedData(GetTargetPlatformManagerRef().GetRunningTargetPlatform());
	}

	// Rerunning construction scripts on every drag update hitches the editor, so wait for the committed change.
	if (ChangeType != EPropertyChangeType::Interactive)
	{
		RebuildDependencies(Providers);
	}
}

void UAnimSequenceTransformProviderData::RebuildDependencies(TConstArrayView<UAnimSequenceTransformProviderData*> Providers)
{
	if (FUObjectThreadContext::Get().IsRoutingPostLoad || IsRunningCookCommandlet())
	{
		return;
	}

	TSet<AActor*> ActorsToRebuild;
	TArray<UInstancedSkinnedMeshComponent*> ComponentsToRefresh;
	TSet<UAnimSequenceTransformProviderData*> ProviderSet(Providers);
	ForEachObjectOfClass(UInstancedSkinnedMeshComponent::StaticClass(), [&ProviderSet, &ActorsToRebuild, &ComponentsToRefresh](UObject* Object)
	{
		UInstancedSkinnedMeshComponent* Component = CastChecked<UInstancedSkinnedMeshComponent>(Object);
		if (!IsValid(Component) || Component->IsTemplate())
		{
			return;
		}

		UAnimSequenceTransformProviderData* TransformProvider = Cast<UAnimSequenceTransformProviderData>(Component->GetTransformProvider());
		const UAnimSequenceTransformProviderDataInstance* Instance = Cast<UAnimSequenceTransformProviderDataInstance>(TransformProvider);
		const bool bReferencesProvider = ProviderSet.Contains(TransformProvider)
			|| (Instance && ProviderSet.Contains(Instance->ParentProvider));
		if (!bReferencesProvider)
		{
			return;
		}

		AActor* Owner = Component->GetOwner();
		const UWorld* World = Owner ? Owner->GetWorld() : nullptr;
		if (Owner && World && World->WorldType == EWorldType::Editor)
		{
			ActorsToRebuild.Add(Owner);
		}
		else
		{
			ComponentsToRefresh.Add(Component);
		}
	});

	for (AActor* Actor : ActorsToRebuild)
	{
		if (IsValid(Actor) && !Actor->IsTemplate())
		{
			Actor->RerunConstructionScripts();
		}
	}

	for (UInstancedSkinnedMeshComponent* Component : ComponentsToRefresh)
	{
		if (IsValid(Component))
		{
			Component->MarkRenderStateDirty();
		}
	}
}

void UAnimSequenceTransformProviderLayerStack::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (Layers.IsEmpty())
	{
		Layers.Emplace();
	}

	Layers[0] = FAnimSequenceTransformProviderLayer();

	if (Layers.Num() > ASTP_MAX_ANIM_SEQUENCE_LAYERS)
	{
		Layers.SetNum(ASTP_MAX_ANIM_SEQUENCE_LAYERS);
	}

	UAnimSequenceTransformProviderData::ForEachReferencingProvider(
		[this](const UAnimSequenceTransformProviderData* Provider)
		{
			return Provider->GetLayerStack() == this && !Provider->IsA<UAnimSequenceTransformProviderDataInstance>();
		},
		[this](UAnimSequenceTransformProviderData* Provider)
		{
			Provider->Layers = Layers;
		},
		PropertyChangedEvent.ChangeType);
}

void UAnimSequenceTransformProviderSequenceList::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Update authored providers. Existing instances remain unchanged snapshots.
	UAnimSequenceTransformProviderData::ForEachReferencingProvider(
		[this](const UAnimSequenceTransformProviderData* Provider)
		{
			return Provider->SequenceList == this && !Provider->IsA<UAnimSequenceTransformProviderDataInstance>();
		},
		[this](UAnimSequenceTransformProviderData* Provider)
		{
			Provider->Sequences = Sequences;
		},
		PropertyChangedEvent.ChangeType);
}

void UAnimSequenceTransformProviderBlendSpaceList::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	UAnimSequenceTransformProviderData::ForEachReferencingProvider(
		[this](const UAnimSequenceTransformProviderData* Provider)
		{
			return Provider->BlendSpaceList == this && !Provider->IsA<UAnimSequenceTransformProviderDataInstance>();
		},
		[this](UAnimSequenceTransformProviderData* Provider)
		{
			Provider->BlendSpaces = BlendSpaces;
		},
		PropertyChangedEvent.ChangeType);
}
#endif

void UAnimSequenceTransformProviderData::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);
	Super::Serialize(Ar);

	if (Ar.CustomVer(FFortniteMainBranchObjectVersion::GUID) >= FFortniteMainBranchObjectVersion::AnimSequenceTransformProviderBounds)
	{
		if (Ar.IsFilterEditorOnly() && !Ar.IsObjectReferenceCollector() && !Ar.ShouldSkipBulkData())
		{
	#if WITH_EDITOR
			if (Ar.IsCooking())
			{
				if (FAnimSequenceTransformProviderCachedData* DataPtr = CacheDerivedData(Ar.CookingTarget()))
				{
					Ar << *DataPtr;
				}
				else
				{
					FAnimSequenceTransformProviderCachedData EmptyData;
					Ar << EmptyData;
				}
			}
			else
	#endif
			{
				Ar << CachedData;
			}
		}
	}

	if (Ar.IsLoading())
	{
		if (Layers.IsEmpty())
		{
			Layers.Emplace();
		}
	}
}

void UAnimSequenceTransformProviderData::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITORONLY_DATA
	// Shared assets author provider assets. Instances retain their serialized snapshots.
	const bool bIsInstance = IsA<UAnimSequenceTransformProviderDataInstance>();

	if (!bIsInstance && SequenceList)
	{
		SequenceList->ConditionalPostLoad();
		Sequences = SequenceList->GetSequences();
	}

	if (!bIsInstance && LayerStack)
	{
		LayerStack->ConditionalPostLoad();
		Layers = LayerStack->GetLayers();
	}

	if (!bIsInstance && BlendSpaceList)
	{
		BlendSpaceList->ConditionalPostLoad();
		BlendSpaces = BlendSpaceList->GetBlendSpaces();
	}
#endif

#if WITH_EDITOR
	if (FApp::CanEverRender() && CachedData.SequenceBounds.IsEmpty())
	{
		BeginCacheDerivedData(GetTargetPlatformManagerRef().GetRunningTargetPlatform());
	}
#endif
}

#if WITH_EDITOR

void UAnimSequenceTransformProviderData::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Sync authored providers from shared assets. Instances are immutable snapshots of this data.
	const bool bIsInstance = IsA<UAnimSequenceTransformProviderDataInstance>();

	++BoundsRevision;

	if (!IsTemplate() && !FUObjectThreadContext::Get().IsRoutingPostLoad)
	{
		MarkPackageDirty();
	}

#if WITH_EDITORONLY_DATA
	if (!bIsInstance && SequenceList)
	{
		Sequences = SequenceList->GetSequences();
	}

	if (!bIsInstance && LayerStack)
	{
		Layers = LayerStack->GetLayers();
	}

	if (!bIsInstance && BlendSpaceList)
	{
		BlendSpaces = BlendSpaceList->GetBlendSpaces();
	}
#endif

	// Ensure layer 0 always exists
	if (Layers.IsEmpty())
	{
		Layers.Emplace();
	}

	// Ensure layer 0 is always the default.
	Layers[0] = FAnimSequenceTransformProviderLayer();

	// Ensure we stay under the maximum layer limit.
	if (Layers.Num() > ASTP_MAX_ANIM_SEQUENCE_LAYERS)
	{
		Layers.SetNum(ASTP_MAX_ANIM_SEQUENCE_LAYERS);
	}

	CookedPlatformKeyHashes.Reset();
	BeginCacheDerivedData(GetTargetPlatformManagerRef().GetRunningTargetPlatform());

	if (bIsInstance)
	{
		FObjectCacheContextScope ObjectCacheScope;
		for (UInstancedSkinnedMeshComponent* Component : ObjectCacheScope.GetContext().GetInstancedSkinnedMeshComponents(this))
		{
			if (Component && IsValid(Component) && Component->GetTransformProvider() == this)
			{
				Component->MarkRenderStateDirty();
			}
		}
	}
	else if (PropertyChangedEvent.ChangeType != EPropertyChangeType::Interactive)
	{
		// Rerunning construction scripts on every drag update hitches the editor, so wait for the committed change.
		UAnimSequenceTransformProviderData* Provider = this;
		RebuildDependencies(MakeArrayView(&Provider, 1));
	}
}

UAnimSequenceTransformProviderData* UAnimSequenceTransformProviderData::CreateFromAnimBankData(UAnimBankData* InAnimBankData)
{
	if (!InAnimBankData)
	{
		return nullptr;
	}

	UPackage* Package = InAnimBankData->GetOutermost();
	const FString NewAssetName = InAnimBankData->GetName() + TEXT("_ASTP");
	const FString NewAssetPath = FPackageName::GetLongPackagePath(Package->GetName()) / NewAssetName;

	if (StaticFindObject(UAnimSequenceTransformProviderData::StaticClass(), nullptr, *NewAssetPath))
	{
		UE_LOGF(LogAnimation, Warning, "CreateFromAnimBankData: Asset already exists at %ls", *NewAssetPath);
		return nullptr;
	}

	UPackage* NewPackage = CreatePackage(*NewAssetPath);
	if (!NewPackage)
	{
		return nullptr;
	}

	UAnimSequenceTransformProviderData* NewProviderData = NewObject<UAnimSequenceTransformProviderData>(NewPackage, *NewAssetName, RF_Public | RF_Standalone);

	if (!NewProviderData)
	{
		return nullptr;
	}

	for (const FAnimBankItem& BankItem : InAnimBankData->AnimBankItems)
	{
		FAnimSequenceTransformProviderSequence Sequence;
		if (BankItem.BankAsset)
		{
			if (!NewProviderData->SkinnedAsset)
			{
				NewProviderData->SkinnedAsset = BankItem.BankAsset->Asset;
			}

			const TArray<FAnimBankSequence>& BankSequences = BankItem.BankAsset->Sequences;
			if (BankSequences.IsValidIndex(BankItem.SequenceIndex))
			{
				const FAnimBankSequence& BankSequence = BankSequences[BankItem.SequenceIndex];
				Sequence.Sequence = BankSequence.Sequence;
				Sequence.PlayRate = BankSequence.PlayRate;
				Sequence.Position = BankSequence.Position;
			}
		}
		NewProviderData->Sequences.Add(Sequence);
	}

	NewProviderData->Layers.Emplace();
	NewProviderData->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(NewProviderData);
	return NewProviderData;
}

UAnimSequenceTransformProviderData* UAnimSequenceTransformProviderData::CreateFromAnimBank(UAnimBank* InAnimBank)
{
	if (!InAnimBank)
	{
		return nullptr;
	}

	UPackage* Package = InAnimBank->GetOutermost();
	const FString NewAssetName = InAnimBank->GetName() + TEXT("_ASTP");
	const FString NewAssetPath = FPackageName::GetLongPackagePath(Package->GetName()) / NewAssetName;

	if (StaticFindObject(UAnimSequenceTransformProviderData::StaticClass(), nullptr, *NewAssetPath))
	{
		UE_LOGF(LogAnimation, Warning, "CreateFromAnimBankData: Asset already exists at %ls", *NewAssetPath);
		return nullptr;
	}

	UPackage* NewPackage = CreatePackage(*NewAssetPath);
	if (!NewPackage)
	{
		return nullptr;
	}

	UAnimSequenceTransformProviderData* NewProviderData = NewObject<UAnimSequenceTransformProviderData>(NewPackage, *NewAssetName, RF_Public | RF_Standalone);

	if (!NewProviderData)
	{
		return nullptr;
	}

	for (const FAnimBankSequence& BankSequence : InAnimBank->Sequences)
	{
		FAnimSequenceTransformProviderSequence Sequence;
		Sequence.Sequence = BankSequence.Sequence;
		Sequence.PlayRate = BankSequence.PlayRate;
		Sequence.Position = BankSequence.Position;
		NewProviderData->Sequences.Add(Sequence);
	}

	NewProviderData->SkinnedAsset = InAnimBank->Asset;
	NewProviderData->Layers.Emplace();
	NewProviderData->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(NewProviderData);
	return NewProviderData;
}

static FString GetUnsupportedBlendSpaceFeatures(const UBlendSpace& BlendSpace)
{
	TArray<const TCHAR*, TInlineAllocator<5>> Unsupported;

	if (BlendSpace.TargetWeightInterpolationSpeedPerSec > 0.0f)
	{
		Unsupported.AddUnique(TEXT("sample weight smoothing"));
	}

	for (const FInterpolationParameter& Parameter : BlendSpace.InterpolationParam)
	{
		if (Parameter.InterpolationTime > 0.0f)
		{
			Unsupported.AddUnique(TEXT("input smoothing"));
		}
	}

	for (const FBlendSample& Sample : BlendSpace.GetBlendSamples())
	{
		if (Sample.bUseSingleFrameForBlending)
		{
			Unsupported.AddUnique(TEXT("single frame samples"));
		}

		const UAnimSequence* Sequence = Cast<UAnimSequence>(Sample.Animation);
		if (Sample.RateScale != 1.0f || (Sequence && Sequence->RateScale != 1.0f))
		{
			Unsupported.AddUnique(TEXT("sample rate scales"));
		}

		if (BlendSpace.bAllowMarkerBasedSync && Sequence && !Sequence->AuthoredSyncMarkers.IsEmpty())
		{
			Unsupported.AddUnique(TEXT("sync markers"));
		}
	}

	return FString::Join(Unsupported, TEXT(", "));
}

EDataValidationResult UAnimSequenceTransformProviderData::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

#if WITH_EDITORONLY_DATA
	const TArray<FAnimSequenceTransformProviderLayer>& EffectiveLayers = LayerStack ? LayerStack->GetLayers() : Layers;
#else
	const TArray<FAnimSequenceTransformProviderLayer>& EffectiveLayers = Layers;
#endif
	const bool bHasAdditiveLayer = EffectiveLayers.ContainsByPredicate([](const FAnimSequenceTransformProviderLayer& Layer)
	{
		return Layer.BlendMode == EAnimSequenceTransformProviderLayerBlendMode::Additive;
	});

	if (BoundsQuality == EAnimSequenceBoundsQuality::PerSequence && bHasAdditiveLayer)
	{
		Context.AddError(FText::Format(LOCTEXT("PerSequenceBoundsWithAdditiveLayer",
			"AnimSequenceTransformProvider {0} cannot use PerSequence bounds with additive layers. Use Conservative or PerPose bounds."),
			FText::FromString(GetPathName())
		));
		Result = EDataValidationResult::Invalid;
	}

#if WITH_EDITORONLY_DATA
	const TArray<FAnimSequenceTransformProviderSequence>& EffectiveSequences = SequenceList ? SequenceList->GetSequences() : Sequences;
	const TArray<FAnimSequenceTransformProviderBlendSpace>& EffectiveBlendSpaces = BlendSpaceList ? BlendSpaceList->GetBlendSpaces() : BlendSpaces;
#else
	const TArray<FAnimSequenceTransformProviderSequence>& EffectiveSequences = Sequences;
	const TArray<FAnimSequenceTransformProviderBlendSpace>& EffectiveBlendSpaces = BlendSpaces;
#endif
	const bool bHasMirroredSequence = EffectiveSequences.ContainsByPredicate([](const FAnimSequenceTransformProviderSequence& Entry)
	{
		return Entry.bMirrored;
	});

	if (bEnableRootMotion)
	{
		for (const FAnimSequenceTransformProviderSequence& Entry : EffectiveSequences)
		{
			if (Entry.Sequence && Entry.Sequence->HasRootMotion() && Entry.RootMotionMode == EAnimSequenceRootMotionMode::Animated)
			{
				Context.AddWarning(FText::Format(LOCTEXT("RootMotionAnimatedRoot",
					"AnimSequenceTransformProvider {0}: sequence {1} enables root motion but uses the Animated root motion mode; it contributes no extracted root motion."),
					FText::FromString(GetPathName()),
					FText::FromString(Entry.Sequence->GetPathName())
				));
			}
		}
	}

	const FAnimSequenceMirrorSnapshot MirrorSnapshot = FAnimSequenceMirrorSnapshot::Build(MirrorDataTable, SkinnedAsset);

	if (!HasAnySequences())
	{
		Context.AddError(FText::Format(LOCTEXT("NoSequences",
			"AnimSequenceTransformProvider {0} has no sequences to play."),
			FText::FromString(GetPathName())
		));
		Result = EDataValidationResult::Invalid;
	}

	if (!SkinnedAsset)
	{
		Context.AddError(FText::Format(LOCTEXT("NoSkinnedAsset",
			"AnimSequenceTransformProvider {0} has no skinned asset."),
			FText::FromString(GetPathName())
		));
		Result = EDataValidationResult::Invalid;
	}

	if (MirrorDataTable && !bEnablePoseMirroring)
	{
		// Mirrored Blend Space samples require the table even when nothing binds to them yet.
		const bool bHasMirroredBlendSample = EffectiveBlendSpaces.ContainsByPredicate([](const FAnimSequenceTransformProviderBlendSpace& Entry)
		{
			return Entry.BlendSpace && Entry.BlendSpace->GetBlendSamples().ContainsByPredicate([](const FBlendSample& Sample)
			{
				return Sample.bMirror;
			});
		});

		if (!bHasMirroredSequence && !bHasMirroredBlendSample)
		{
			Context.AddWarning(FText::Format(LOCTEXT("UnusedMirrorDataTable",
				"AnimSequenceTransformProvider {0} assigns mirror data table {1}, but Enable Pose Mirroring is off and no sequence is mirrored. Clear the table to avoid building unused mirror data."),
				FText::FromString(GetPathName()),
				FText::FromString(MirrorDataTable->GetPathName())
			));
		}
	}

	if (bHasMirroredSequence && SkinnedAsset && !MirrorSnapshot.IsValid())
	{
		Context.AddWarning(FText::Format(LOCTEXT("UnresolvedMirrorDataTable",
			"AnimSequenceTransformProvider {0} has mirrored sequences, but no mirror data table resolves against skinned asset {1}. Those sequences play unmirrored."),
			FText::FromString(GetPathName()),
			FText::FromString(SkinnedAsset->GetPathName())
		));
	}

	if (SkinnedAsset)
	{
		const FSkeletalMeshRenderData* RenderData = SkinnedAsset->GetResourceForRendering();
		if (RenderData)
		{
			if (!RenderData->HasUnifiedBoneMap())
			{
				Context.AddError(FText::Format(LOCTEXT("NoUnifiedBoneMap",
					"AnimSequenceTransformProvider {0} requires 'Optimize for Instancing' on skinned asset {1}. It can be enabled in the skeletal mesh build settings."),
					FText::FromString(GetPathName()),
					FText::FromString(SkinnedAsset->GetPathName())
				));
				Result = EDataValidationResult::Invalid;
			}

			const bool bHasMeshSpaceLayer = EffectiveLayers.ContainsByPredicate([](const FAnimSequenceTransformProviderLayer& Layer) { return Layer.bMeshSpaceRotation; });
			const int32 MaxBonesPerGroup = bHasMeshSpaceLayer ? ASTP_MAX_BONES_PER_GROUP_MESHSPACE : ASTP_MAX_BONES_PER_GROUP;
			const int32 MaxPerPoseBones = ASTP_MAX_DYNAMIC_BOUNDS_COMPACT_BONES;
			TArray<FBoneIndexType> LODBonesScratch;
			for (const FSkeletalMeshLODRenderData& LODData : RenderData->LODRenderData)
			{
				if (LODData.RequiredBones.Num() > MaxBonesPerGroup)
				{
					Context.AddError(FText::Format(LOCTEXT("TooManyBones",
						"AnimSequenceTransformProvider {0} skinned asset {1} LOD has {2} bones which exceeds the maximum of {3}.{4}"),
						FText::FromString(GetPathName()),
						FText::FromString(SkinnedAsset->GetPathName()),
						FText::AsNumber(LODData.RequiredBones.Num()),
						FText::AsNumber(MaxBonesPerGroup),
						bHasMeshSpaceLayer ? LOCTEXT("MeshSpaceNote", " Limit is reduced due to mesh-space rotation layer.") : FText::GetEmpty()
					));
					Result = EDataValidationResult::Invalid;
				}
				else if (MirrorSnapshot.IsValid())
				{
					const int32 NumLODBones = UE::AnimSequenceTransformProvider::GatherLODBones(*SkinnedAsset, LODData, false, MirrorSnapshot, LODBonesScratch).Num();
					if (NumLODBones > MaxBonesPerGroup)
					{
						Context.AddError(FText::Format(LOCTEXT("TooManyBonesWithMirrorPartners",
							"AnimSequenceTransformProvider {0} skinned asset {1} LOD needs {2} bones including mirror partners from {3}, which exceeds the maximum of {4}."),
							FText::FromString(GetPathName()),
							FText::FromString(SkinnedAsset->GetPathName()),
							FText::AsNumber(NumLODBones),
							FText::FromString(MirrorDataTable->GetPathName()),
							FText::AsNumber(MaxBonesPerGroup)
						));
						Result = EDataValidationResult::Invalid;
					}
				}

				if (BoundsQuality == EAnimSequenceBoundsQuality::PerPose
					&& LODData.RequiredBones.Num() > MaxPerPoseBones)
				{
					Context.AddWarning(FText::Format(LOCTEXT("TooManyPerPoseBones",
						"AnimSequenceTransformProvider {0} skinned asset {1} LOD has {2} bones, exceeding the PerPose bounds limit of {3}."),
						FText::FromString(GetPathName()),
						FText::FromString(SkinnedAsset->GetPathName()),
						FText::AsNumber(LODData.RequiredBones.Num()),
						FText::AsNumber(MaxPerPoseBones)
					));
				}
			}
		}
	}

	for (int32 SequenceIndex = 0; SequenceIndex < Sequences.Num(); ++SequenceIndex)
	{
		if (!IsSequenceValid(SequenceIndex))
		{
			continue;
		}

		const FAnimSequenceTransformProviderSequence& Entry = Sequences[SequenceIndex];
		if (Entry.Sequence == nullptr)
		{
			Context.AddError(FText::Format(LOCTEXT("NullSequence",
				"AnimSequenceTransformProvider {0} invalid null sequence."),
				FText::FromString(GetPathName())
			));
			Result = EDataValidationResult::Invalid;
			continue;
		}

		const FFrameRate SampleRate = Entry.Sequence->GetSamplingFrameRate();
		const int32 NumFrames = SampleRate.AsFrameTime(Entry.Sequence->GetPlayLength()).RoundToFrame().Value;
		if (NumFrames > ASTP_MAX_KEY_INDEX)
		{
			Context.AddWarning(FText::Format(LOCTEXT("TooManyFrames",
				"AnimSequenceTransformProvider {0} sequence {1} has {2} frames which exceeds the maximum of {3}. Frames will be clamped."),
				FText::FromString(GetPathName()),
				FText::FromString(Entry.Sequence->GetPathName()),
				FText::AsNumber(NumFrames),
				FText::AsNumber(ASTP_MAX_KEY_INDEX)
			));
		}

		// PerSequence and Conservative bounds are unions over every frame, so an animated root makes them span the whole path it
		// travels. Warn once that path is larger than the mesh itself, which at least doubles the bounds.
		if (Entry.RootMotionMode == EAnimSequenceRootMotionMode::Animated && BoundsQuality != EAnimSequenceBoundsQuality::PerPose && SkinnedAsset)
		{
			const FBox RootTravel = UE::AnimSequenceTransformProvider::Private::ComputeRootTravel(*Entry.Sequence, NumFrames);
			const double TravelDistance = RootTravel.IsValid ? RootTravel.GetSize().GetMax() : 0.0;
			if (TravelDistance > SkinnedAsset->GetBounds().SphereRadius)
			{
				Context.AddWarning(FText::Format(LOCTEXT("AnimatedRootMotionBounds",
					"AnimSequenceTransformProvider {0} sequence {1} uses Animated root motion and its root travels {2} cm, but bounds quality is {3}. These bounds cover the whole path, so instances are culled with very large bounds. Use PerPose bounds or RefPose root motion."),
					FText::FromString(GetPathName()),
					FText::FromString(Entry.Sequence->GetPathName()),
					FText::AsNumber(FMath::RoundToInt(TravelDistance)),
					UEnum::GetDisplayValueAsText(BoundsQuality)
				));
			}
		}

		const USkeleton* SourceSkeleton = Entry.Sequence->GetSkeleton();

		if (SourceSkeleton == nullptr)
		{
			Context.AddError(FText::Format(LOCTEXT("NullSourceSkeleton",
				"AnimSequenceTransformProvider {0} sequence {1} has a null skeleton."),
				FText::FromString(GetPathName()),
				FText::FromString(Entry.Sequence->GetPathName())
			));
			Result = EDataValidationResult::Invalid;
			continue;
		}

		if (SkinnedAsset)
		{
			const USkeleton* TargetSkeleton = SkinnedAsset->GetSkeleton();

			if (TargetSkeleton == nullptr)
			{
				Context.AddError(FText::Format(LOCTEXT("NullTargetSkeleton",
					"AnimSequenceTransformProvider {0} skinned mesh {1} has a null skeleton."),
					FText::FromString(GetPathName()),
					FText::FromString(SkinnedAsset->GetPathName())
				));
				Result = EDataValidationResult::Invalid;
				continue;
			}

			if (SourceSkeleton != TargetSkeleton)
			{
				const FSkeletonRemapping& SkeletonRemapping = UE::Anim::FSkeletonRemappingRegistry::Get().GetRemapping(SourceSkeleton, TargetSkeleton);

				if (!SkeletonRemapping.IsValid())
				{
					Context.AddError(FText::Format(LOCTEXT("IncompatibleSkeletons",
						"AnimSequenceTransformProvider {0} Incompatible skeletons: sequence {1} uses skeleton {2}, but skinned asset {3} uses skeleton {4} with no valid remapping."),
						FText::FromString(GetPathName()),
						FText::FromString(Entry.Sequence->GetPathName()),
						FText::FromString(SourceSkeleton->GetPathName()),
						FText::FromString(SkinnedAsset->GetPathName())
					));
					Result = EDataValidationResult::Invalid;
					continue;
				}
			}
		}
	}

	// Mirrors the resolution rules instances use, so anything that fails proxy creation fails validation.
	for (int32 BlendSpaceIndex = 0; BlendSpaceIndex < EffectiveBlendSpaces.Num(); BlendSpaceIndex++)
	{
		const UBlendSpace* BlendSpace = EffectiveBlendSpaces[BlendSpaceIndex].BlendSpace;
		if (!BlendSpace)
		{
			Context.AddError(FText::Format(LOCTEXT("NullBlendSpace",
				"AnimSequenceTransformProvider {0} has a null blend space at index {1}."),
				FText::FromString(GetPathName()),
				FText::AsNumber(BlendSpaceIndex)
			));
			Result = EDataValidationResult::Invalid;
			continue;
		}

		const TArray<FBlendSample>& Samples = BlendSpace->GetBlendSamples();
		if (Samples.IsEmpty())
		{
			Context.AddError(FText::Format(LOCTEXT("EmptyBlendSpace",
				"AnimSequenceTransformProvider {0} blend space {1} at index {2} has no samples."),
				FText::FromString(GetPathName()),
				FText::FromString(BlendSpace->GetPathName()),
				FText::AsNumber(BlendSpaceIndex)
			));
			Result = EDataValidationResult::Invalid;
			continue;
		}

		const FString UnsupportedFeatures = GetUnsupportedBlendSpaceFeatures(*BlendSpace);
		if (!UnsupportedFeatures.IsEmpty())
		{
			Context.AddWarning(FText::Format(LOCTEXT("BlendSpaceUnsupportedFeatures",
				"AnimSequenceTransformProvider {0} blend space {1} uses {2}, which instances ignore."),
				FText::FromString(GetPathName()),
				FText::FromString(BlendSpace->GetPathName()),
				FText::FromString(UnsupportedFeatures)
			));
		}

		bool bReportedMirrorTable = false;
		for (int32 SampleIndex = 0; SampleIndex < Samples.Num(); ++SampleIndex)
		{
			const FBlendSample& Sample = Samples[SampleIndex];
			const UAnimSequence* SampleSequence = Cast<UAnimSequence>(Sample.Animation);
			if (!SampleSequence)
			{
				Context.AddError(FText::Format(LOCTEXT("BlendSpaceSampleNotSequence",
					"AnimSequenceTransformProvider {0} blend space {1} contains a sample that is not an animation sequence."),
					FText::FromString(GetPathName()),
					FText::FromString(BlendSpace->GetPathName())
				));
				Result = EDataValidationResult::Invalid;
				continue;
			}

			if (Sample.bMirror && !bReportedMirrorTable && (!MirrorDataTable || BlendSpace->GetMirrorDataTable() != MirrorDataTable))
			{
				bReportedMirrorTable = true;
				Context.AddError(FText::Format(LOCTEXT("BlendSpaceMirrorTableMismatch",
					"AnimSequenceTransformProvider {0} blend space {1} has mirrored samples, but its mirror data table does not match the provider's."),
					FText::FromString(GetPathName()),
					FText::FromString(BlendSpace->GetPathName())
				));
				Result = EDataValidationResult::Invalid;
			}

			const int32 SequenceIndex = EffectiveSequences.IndexOfByPredicate([SampleSequence, &Sample](const FAnimSequenceTransformProviderSequence& Entry)
			{
				return Entry.Sequence == SampleSequence && Entry.bMirrored == Sample.bMirror;
			});

			if (SequenceIndex == INDEX_NONE || SequenceIndex > FAnimSequenceTrackPackedData::MaxBlendSpaceSampleSequenceIndex)
			{
				Context.AddError(FText::Format(LOCTEXT("BlendSpaceSampleNotInSequences",
					"AnimSequenceTransformProvider {0} blend space {1} sample {2} ({3}, {4}) has no sequence entry with the same animation and mirror state."),
					FText::FromString(GetPathName()),
					FText::FromString(BlendSpace->GetPathName()),
					FText::AsNumber(SampleIndex),
					FText::FromString(SampleSequence->GetName()),
					Sample.bMirror ? LOCTEXT("SampleMirrored", "mirrored") : LOCTEXT("SampleUnmirrored", "unmirrored")
				));
				Result = EDataValidationResult::Invalid;
			}
		}
	}

	return Result;
}

#endif // WITH_EDITOR

///////////////////////////////////////////////////////////////////////////////////////////////////

UAnimSequenceTransformProviderDataInstance* UAnimSequenceTransformProviderDataInstance::CreateAnimSequenceTransformProviderDataInstance(UAnimSequenceTransformProviderData* ProviderData, UInstancedSkinnedMeshComponent* Owner)
{
	if (IsValid(ProviderData) && IsValid(Owner))
	{
		UAnimSequenceTransformProviderDataInstance* AnimSequenceInstance = NewObject<UAnimSequenceTransformProviderDataInstance>(Owner);
		AnimSequenceInstance->InitializeSnapshotFromProvider(ProviderData);
		return AnimSequenceInstance;
	}

	return nullptr;
}

void UAnimSequenceTransformProviderDataInstance::InitializeSnapshotFromProvider(UAnimSequenceTransformProviderData* ProviderData)
{
	check(ProviderData);
	check(SequenceSlots.GetNumTracks() == 0);

	ParentProvider = ProviderData;
	SkinnedAsset = ProviderData->SkinnedAsset;
	BoundsQuality = ProviderData->BoundsQuality;
	BoundsRevision = ProviderData->BoundsRevision;
	Layers = ProviderData->Layers;
	BlendSpaces = ProviderData->BlendSpaces;
	MirrorDataTable = ProviderData->MirrorDataTable;
	Sequences = ProviderData->Sequences;

	bEnablePoseMirroring = ProviderData->bEnablePoseMirroring;
	bEnableBlendTracking = ProviderData->bEnableBlendTracking;
	bEnableRootMotion = ProviderData->bEnableRootMotion;

	for (int32 SequenceIndex = 0; SequenceIndex < Sequences.Num(); ++SequenceIndex)
	{
		FAnimSequenceSlotData SlotData;
		SlotData.bUserAllocated = false;
		verify(SequenceSlots.AllocateTrack(SlotData) == SequenceIndex);
	}

	for (FAnimSequenceTransformProviderSequence& Sequence : Sequences)
	{
		if (Sequence.Sequence)
		{
			Sequence.Sequence->ConditionalPostLoad();
		}
	}

	for (FAnimSequenceTransformProviderBlendSpace& BlendSpace : BlendSpaces)
	{
		if (BlendSpace.BlendSpace)
		{
			BlendSpace.BlendSpace->ConditionalPostLoad();
		}
	}

	const bool bMarkDirty = false;
	InitLayerPools(bMarkDirty);

	// Declared slots resolve from the parent's cooked bounds through the seeded cache.
	RebuildSnapshotBounds();
}

void UAnimSequenceTransformProviderDataInstance::ReconcileSnapshotDeclarationSlots()
{
	// Declarations beyond the pool, such as sequences added by an edit, need a slot. Within the pool, a
	// released slot keeps a null entry and stays a tombstone. No runtime API leaves an inactive slot
	// holding a sequence, so one that does was authored by an edit (for example, re-growing the list
	// after it shrank) and is a declaration again.
	const int32 NumRecordedSlots = SequenceSlots.GetNumTracks();
	for (int32 SequenceIndex = 0; SequenceIndex < Sequences.Num(); ++SequenceIndex)
	{
		const bool bIsNewDeclaration = SequenceIndex >= NumRecordedSlots;
		const bool bIsAuthoredDeclaration = !SequenceSlots.IsActiveIndex(SequenceIndex) && Sequences[SequenceIndex].Sequence;
		if (bIsNewDeclaration || bIsAuthoredDeclaration)
		{
			FAnimSequenceSlotData SlotData;
			SlotData.bUserAllocated = false;
			verify(SequenceSlots.AllocateTrackAt(SequenceIndex, SlotData) == SequenceIndex);
		}
	}
}

void UAnimSequenceTransformProviderDataInstance::RebuildSnapshotDerivedState()
{
	ReconcileSnapshotDeclarationSlots();

	for (FAnimSequenceTransformProviderSequence& Sequence : Sequences)
	{
		if (Sequence.Sequence)
		{
			Sequence.Sequence->ConditionalPostLoad();
		}
	}

	for (FAnimSequenceTransformProviderBlendSpace& BlendSpace : BlendSpaces)
	{
		if (BlendSpace.BlendSpace)
		{
			BlendSpace.BlendSpace->ConditionalPostLoad();
		}
	}

	const bool bMarkDirty = false;
	InitLayerPools(bMarkDirty);

	if (SequenceSlots.GetNumTracks() > Sequences.Num())
	{
		TArray<int32> InvalidActiveSlots;
		SequenceSlots.EnumerateActiveTracks([this, &InvalidActiveSlots](int32 SequenceIndex)
		{
			if (!Sequences.IsValidIndex(SequenceIndex))
			{
				InvalidActiveSlots.Add(SequenceIndex);
			}
		});

		for (const int32 SequenceIndex : InvalidActiveSlots)
		{
			SequenceSlots.DeallocateTrack(SequenceIndex);
		}

		if (!InvalidActiveSlots.IsEmpty())
		{
			UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: deactivated %d invalid sequence slots while loading instance '%ls'.", InvalidActiveSlots.Num(), *GetPathName());
		}
	}

	SequenceSlots.SetAllDirty();

	for (FAnimSequenceTrackPool& Pool : TrackPools)
	{
		Pool.SetAllDirty();
	}

	RebuildSnapshotBounds();
	bNeedsPostLoadInit = true;
}

bool UAnimSequenceTransformProviderDataInstance::IsSequenceValid(int32 SequenceIndex) const
{
	return SequenceSlots.IsActiveIndex(SequenceIndex)
		&& Sequences.IsValidIndex(SequenceIndex)
		&& Sequences[SequenceIndex].Sequence;
}

bool UAnimSequenceTransformProviderDataInstance::IsSequenceSlotActive(int32 SequenceIndex) const
{
	return SequenceSlots.IsActiveIndex(SequenceIndex);
}

static void FillRenderSequenceBounds(FAnimSequenceTransformProviderRenderSequence& Entry, const FAnimSequenceSlotData& SlotData)
{
	Entry.Bounds = SlotData.Bounds.GetBounds();
	Entry.BoundsGeneration = SlotData.Bounds.GetPendingGeneration();
	Entry.bBoundsExact = SlotData.Bounds.IsExact();
	Entry.OppositeMirrorBounds = SlotData.OppositeMirrorBounds.GetBounds();
	Entry.OppositeMirrorBoundsGeneration = SlotData.OppositeMirrorBounds.GetPendingGeneration();
	Entry.bOppositeMirrorBoundsExact = SlotData.OppositeMirrorBounds.IsExact();
}

TArray<FAnimSequenceTransformProviderRenderSequence> UAnimSequenceTransformProviderDataInstance::BuildRenderSequences() const
{
	TArray<FAnimSequenceTransformProviderRenderSequence> Entries = Super::BuildRenderSequences();
	for (int32 SequenceIndex = 0; SequenceIndex < Entries.Num(); ++SequenceIndex)
	{
		if (SequenceSlots.IsActiveIndex(SequenceIndex))
		{
			FillRenderSequenceBounds(Entries[SequenceIndex], SequenceSlots.GetData(SequenceIndex));
			Entries[SequenceIndex].BoundsRevision = BoundsRevision;
		}
	}
	return Entries;
}

bool UAnimSequenceTransformProviderDataInstance::IsEnabled() const
{
	// An instance without tracks, a skinned asset, or active sequence slots cannot render.
	if (TrackPools.IsEmpty() || TrackPools[0].GetNumTracks() == 0 || !SkinnedAsset)
	{
		return false;
	}

	// Released slots are tombstones and are skipped; only live entries have to be playable. An
	// instance whose slots have all been released has nothing to drive the tracks with.
	return SequenceSlots.HasActiveTracks() && bAllActiveSlotsPlayable;
}

uint32 UAnimSequenceTransformProviderDataInstance::GetUniqueAnimationCount(const USkinnedAsset* /*SkinnedAsset*/) const
{
	return !TrackPools.IsEmpty() ? TrackPools[0].GetNumTracks() : 0;
}

uint32 UAnimSequenceTransformProviderDataInstance::GetSkinningDataOffset(int32 InstanceIndex, const FTransform& ComponentTransform, const FSkinnedMeshInstanceData& InstanceData) const
{
	const uint32 AnimationIndex = InstanceData.AnimationIndex;
	if (!TrackPools.IsEmpty() && AnimationIndex < uint32(TrackPools[0].GetNumTracks()))
	{
		return AnimationIndex * 2u;
	}

	return 0u;
}

bool UAnimSequenceTransformProviderDataInstance::HasAnimationBounds() const
{
	return SequenceBoundsUnion.SphereRadius > 0.0f;
}

bool UAnimSequenceTransformProviderDataInstance::GetAnimationBounds(uint32 /*TrackIndex*/, FRenderBounds& OutBounds) const
{
	if (SequenceBoundsUnion.SphereRadius <= 0.0f)
	{
		return false;
	}

	OutBounds = FRenderBounds(SequenceBoundsUnion);
	return true;
}

UTransformProviderData* UAnimSequenceTransformProviderDataInstance::GetRootTransformProvider()
{
	return this;
}

bool UAnimSequenceTransformProviderDataInstance::IsCompiling() const
{
	return Super::IsCompiling();
}

FTransformProviderRenderProxy* UAnimSequenceTransformProviderDataInstance::CreateRenderProxy(FInstancedSkinningSceneExtensionProxy* SceneExtensionProxy) const
{
	for (int32 BlendSpaceIndex = 0; BlendSpaceIndex < BlendSpaces.Num(); ++BlendSpaceIndex)
	{
		if (!IsBlendSpaceResolved(BlendSpaceIndex))
		{
			UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: instance '%ls' has unresolved blend space %d. Validate the provider asset for details.", *GetPathName(), BlendSpaceIndex);
			return nullptr;
		}
	}

	FAnimSequenceMirrorSnapshot MirrorSnapshot = FAnimSequenceMirrorSnapshot::Build(MirrorDataTable, SceneExtensionProxy->GetSkinnedAsset());
	if (IsValidFor(SceneExtensionProxy, MirrorSnapshot))
	{
		return new FAnimSequenceTransformProviderProxy(BuildRenderSequences(), SceneExtensionProxy, *RenderData, MoveTemp(MirrorSnapshot), bEnablePoseMirroring, BoundsQuality, const_cast<UAnimSequenceTransformProviderDataInstance*>(this));
	}
	return nullptr;
}

void UAnimSequenceTransformProviderDataInstance::BeginDestroy()
{
	if (WorldTickEndHandle.IsValid())
	{
		FWorldDelegates::OnWorldTickEnd.Remove(WorldTickEndHandle);
		WorldTickEndHandle.Reset();
	}
	PendingBoundsResults.Reset();

	ENQUEUE_RENDER_COMMAND(AnimSequenceDataInstanceRelease)([RenderData = MoveTemp(RenderData)](FRHICommandList&) mutable
	{
		// Move destruction onto the render thread.
	});

	TrackerData.Reset();
	RootMotionState = nullptr;
	Super::BeginDestroy();
}

void UAnimSequenceTransformProviderDataInstance::MarkOwnerRenderStateDirty()
{
	if (!CachedOwnerComponent)
	{
		CachedOwnerComponent = GetTypedOuter<UInstancedSkinnedMeshComponent>();
	}

	if (IsValid(CachedOwnerComponent))
	{
		CachedOwnerComponent->MarkTransformProviderDirty();
	}
}

void UAnimSequenceTransformProviderDataInstance::RecreateOwnerRenderState()
{
	if (!CachedOwnerComponent)
	{
		CachedOwnerComponent = GetTypedOuter<UInstancedSkinnedMeshComponent>();
	}

	if (IsValid(CachedOwnerComponent))
	{
		CachedOwnerComponent->MarkRenderStateDirty();
	}
}

void UAnimSequenceTransformProviderDataInstance::EnqueueBoundsFromRenderThread(TConstArrayView<FAnimSequenceTransformProviderBoundsResult> Results)
{
	check(IsInGameThread());
	if (HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed))
	{
		return;
	}

	PendingBoundsResults.Append(Results.GetData(), Results.Num());

	if (!WorldTickEndHandle.IsValid())
	{
		WorldTickEndHandle = FWorldDelegates::OnWorldTickEnd.AddUObject(this, &UAnimSequenceTransformProviderDataInstance::DrainPendingBounds);
	}
}

void UAnimSequenceTransformProviderDataInstance::DrainPendingBounds(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	check(IsInGameThread());

	FWorldDelegates::OnWorldTickEnd.Remove(WorldTickEndHandle);
	WorldTickEndHandle.Reset();

	TArray<FAnimSequenceTransformProviderBoundsResult> Results = MoveTemp(PendingBoundsResults);
	PendingBoundsResults.Reset();
	bool bAppliedAnyResult = false;
	const FAnimSequenceBoundsCache::FContext BoundsContext = MakeBoundsContext();

	for (const FAnimSequenceTransformProviderBoundsResult& Result : Results)
	{
		const int32 SlotIndex = Result.SequenceIndex;
		if (!IsSequenceValid(SlotIndex))
		{
			continue;
		}

		// The renderer has completed this generation whether or not it was accepted, so the variant stops waiting either way.
		FAnimSequenceSlotData SlotData = SequenceSlots.GetData(SlotIndex);
		if (BoundsCache.ApplyFitResult(SlotData, Sequences[SlotIndex], BoundsContext, Result))
		{
			const bool bDirty = false;
			SequenceSlots.UpdateTrack(SlotIndex, SlotData, bDirty);
			bAppliedAnyResult = true;
			ValidateBoundsParity(Sequences[SlotIndex], Result);
		}
	}

	if (bAppliedAnyResult)
	{
		MarkSequenceDataChanged();
	}
}

bool UAnimSequenceTransformProviderDataInstance::RebuildSequenceSlotSummary()
{
	const FBoxSphereBounds PreviousBounds = SequenceBoundsUnion;

	SequenceBoundsUnion = BoundsQuality == EAnimSequenceBoundsQuality::Conservative
		? GetProvisionalBoundsSeed()
		: FBoxSphereBounds(ForceInit);

	bAllActiveSlotsPlayable = true;
	bool bHasBounds = SequenceBoundsUnion.SphereRadius > 0.0f;
	SequenceSlots.EnumerateActiveTracks([this, &bHasBounds](int32 SlotIndex)
	{
		bAllActiveSlotsPlayable &= Sequences.IsValidIndex(SlotIndex) && Sequences[SlotIndex].Sequence != nullptr;

		const FAnimSequenceSlotData& SlotData = SequenceSlots.GetData(SlotIndex);
		const FBoxSphereBounds SlotBounds = SlotData.Bounds.IsResolved()
			? SlotData.Bounds.GetBounds()
			: GetProvisionalBoundsSeed();
		SequenceBoundsUnion = bHasBounds ? SequenceBoundsUnion + SlotBounds : SlotBounds;
		bHasBounds |= SlotBounds.SphereRadius > 0.0f;

		if (bEnablePoseMirroring && SlotData.OppositeMirrorBounds.IsResolved())
		{
			const FBoxSphereBounds& OppositeBounds = SlotData.OppositeMirrorBounds.GetBounds();
			SequenceBoundsUnion = bHasBounds ? SequenceBoundsUnion + OppositeBounds : OppositeBounds;
			bHasBounds = true;
		}
	});

	return !SequenceBoundsUnion.Origin.Equals(PreviousBounds.Origin)
		|| !SequenceBoundsUnion.BoxExtent.Equals(PreviousBounds.BoxExtent)
		|| !FMath::IsNearlyEqual(SequenceBoundsUnion.SphereRadius, PreviousBounds.SphereRadius);
}

void UAnimSequenceTransformProviderDataInstance::MarkSequenceDataChanged()
{
	if (RebuildSequenceSlotSummary())
	{
		MarkOwnerBoundsDirty();
	}

	MarkOwnerRenderStateDirty();
}

FAnimSequenceBoundsCacheKey FAnimSequenceBoundsCache::MakeKey(const UAnimSequence* Sequence, EAnimSequenceRootMotionMode RootMotionMode, bool bPoseMirrored)
{
	return FAnimSequenceBoundsCacheKey{ Sequence, RootMotionMode, bPoseMirrored };
}

FAnimSequenceSlotBounds FAnimSequenceBoundsCache::ResolveVariant(
	const FAnimSequenceTransformProviderSequence& Entry,
	bool bPoseMirrored,
	const FContext& Context)
{
	if (const FBoxSphereBounds* ExactBounds = ExactBoundsByKey.Find(MakeKey(Entry.Sequence, Entry.RootMotionMode, bPoseMirrored)))
	{
		return FAnimSequenceSlotBounds::MakeExact(*ExactBounds);
	}

	if (Context.Seed.SphereRadius <= 0.0f)
	{
		return FAnimSequenceSlotBounds();
	}

	return FAnimSequenceSlotBounds::MakePending(Context.Seed, NextGeneration++);
}

bool FAnimSequenceBoundsCache::ResolveSlot(
	FAnimSequenceSlotData& Slot,
	const FAnimSequenceTransformProviderSequence& Entry,
	const FContext& Context)
{
	// A mirror request that cannot resolve plays unmirrored, so it resolves (and caches) as unmirrored.
	Slot.Bounds = Entry.Sequence ? ResolveVariant(Entry, Entry.bMirrored && Context.bCanMirror, Context) : FAnimSequenceSlotBounds();

	// When nothing can mirror, the opposite pose is the declared pose, so it is not tracked separately.
	const bool bTrackOpposite = Entry.Sequence && Context.bPoseMirroring && Context.bCanMirror;
	Slot.OppositeMirrorBounds = bTrackOpposite ? ResolveVariant(Entry, !Entry.bMirrored, Context) : FAnimSequenceSlotBounds();

	return Slot.Bounds.IsResolved();
}

bool FAnimSequenceBoundsCache::ApplyFitResult(
	FAnimSequenceSlotData& Slot,
	const FAnimSequenceTransformProviderSequence& Entry,
	const FContext& Context,
	const FAnimSequenceTransformProviderBoundsResult& Result)
{
	// The generation identifies the fit: only a variant still pending on it accepts the result.
	const bool bOppositeMirror = Entry.bMirrored != Result.bMirrored;
	// Matches ResolveSlot: the opposite variant is only tracked when pose mirroring can actually mirror.
	if (bOppositeMirror && !(Context.bPoseMirroring && Context.bCanMirror))
	{
		return false;
	}

	const bool bAccepted = Result.bHasAcceptedShapes
		&& !Result.Bounds.ContainsNaN()
		&& Result.Bounds.SphereRadius > 0.0f;

	FAnimSequenceSlotBounds& Variant = bOppositeMirror ? Slot.OppositeMirrorBounds : Slot.Bounds;
	if (!Variant.ApplyFitResult(Result.Generation, bAccepted ? &Result.Bounds : nullptr))
	{
		return false;
	}

	if (bAccepted)
	{
		ExactBoundsByKey.Add(MakeKey(Entry.Sequence, Entry.RootMotionMode, Result.bPoseMirrored), Result.Bounds);
	}

	return true;
}

bool UAnimSequenceTransformProviderDataInstance::CanMirror() const
{
	return FAnimSequenceMirrorSnapshot::CanResolve(MirrorDataTable, SkinnedAsset);
}

FAnimSequenceBoundsCache::FContext UAnimSequenceTransformProviderDataInstance::MakeBoundsContext() const
{
	FAnimSequenceBoundsCache::FContext Context;
	Context.bCanMirror = CanMirror();
	Context.bPoseMirroring = bEnablePoseMirroring;
	Context.Seed = GetProvisionalBoundsSeed();
	return Context;
}

void UAnimSequenceTransformProviderDataInstance::RebuildSnapshotBounds()
{
	// Order matters: the seed fills the fresh cache, and slots resolve against that cache.
	BoundsCache.ResetCache();
	SeedBoundsFromParent();
	RefreshSnapshotSequenceBounds();
}

void UAnimSequenceTransformProviderDataInstance::ValidateBoundsParity(const FAnimSequenceTransformProviderSequence& Entry, const FAnimSequenceTransformProviderBoundsResult& Result) const
{
	if (!UE::AnimSequenceTransformProvider::Private::IsBoundsParityValidationEnabled() || !Result.bHasAcceptedShapes)
	{
		return;
	}

	// Looked up when the fit arrives rather than when the slot was seeded: the parent may still have been compiling then.
	const FAnimSequenceBoundsCacheKey FitKey = FAnimSequenceBoundsCache::MakeKey(Entry.Sequence, Entry.RootMotionMode, Result.bPoseMirrored);
	const FBoxSphereBounds* CookedBounds = nullptr;
	ForEachParentCookedBounds([&FitKey, &CookedBounds](const FAnimSequenceBoundsCacheKey& Key, const FBoxSphereBounds& Bounds)
	{
		if (Key == FitKey)
		{
			CookedBounds = &Bounds;
		}
	});

	if (!CookedBounds)
	{
		return;
	}

	// The cook can sample fewer frames than the fit, so the boxes are compared with a small tolerance rather than for equality.
	const FBox CookedBox = CookedBounds->GetBox();
	const FBox FitBox = Result.Bounds.GetBox();
	const double Tolerance = FMath::Max(1.0, 0.02 * CookedBox.GetExtent().GetMax());
	const double Difference = FMath::Max((FitBox.Min - CookedBox.Min).GetAbsMax(), (FitBox.Max - CookedBox.Max).GetAbsMax());
	const FString SequenceName = Entry.Sequence ? Entry.Sequence->GetName() : FString(TEXT("None"));
	if (Difference > Tolerance)
	{
		UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider bounds parity mismatch: sequence '%ls' (pose mirrored %d) on '%ls' differs by %.2f cm (tolerance %.2f). Cooked min %ls max %ls, GPU fit min %ls max %ls.",
			*SequenceName, Result.bPoseMirrored ? 1 : 0, *GetPathName(), Difference, Tolerance,
			*CookedBox.Min.ToString(), *CookedBox.Max.ToString(), *FitBox.Min.ToString(), *FitBox.Max.ToString());
	}
	else
	{
		UE_LOGF(LogAnimation, Display, "AnimSequenceTransformProvider bounds parity match: sequence '%ls' (pose mirrored %d) on '%ls' within %.2f cm (tolerance %.2f).",
			*SequenceName, Result.bPoseMirrored ? 1 : 0, *GetPathName(), Difference, Tolerance);
	}
}

void UAnimSequenceTransformProviderDataInstance::ForEachParentCookedBounds(TFunctionRef<void(const FAnimSequenceBoundsCacheKey&, const FBoxSphereBounds&)> Visit) const
{
	// Cooked bounds describe the parent's mesh and are only complete once it has compiled.
	const UAnimSequenceTransformProviderData* Parent = ParentProvider;
	if (!Parent || Parent->IsCompiling() || Parent->SkinnedAsset != SkinnedAsset)
	{
		return;
	}

	// Snapshots do not serialize bounds. The parent's cooked sweeps are exact for any entry the snapshot still shares with
	// it. Sweeps that actually mirrored also depend on the mirror table, so they are only shared when both use the same one.
	const TArray<FBoxSphereBounds>& CookedBounds = Parent->CachedData.SequenceBounds;
	const int32 NumCookedSequences = FMath::Min(Parent->Sequences.Num(), CookedBounds.Num());
	for (int32 SequenceIndex = 0; SequenceIndex < NumCookedSequences; ++SequenceIndex)
	{
		const FAnimSequenceTransformProviderSequence& Entry = Parent->Sequences[SequenceIndex];
		if (!Entry.Sequence || CookedBounds[SequenceIndex].SphereRadius <= 0.0f)
		{
			continue;
		}

		const bool bCookedMirrored = Entry.bMirrored && FAnimSequenceMirrorSnapshot::CanResolve(Parent->MirrorDataTable, Parent->SkinnedAsset);
		if (bCookedMirrored && Parent->MirrorDataTable != MirrorDataTable)
		{
			continue;
		}

		Visit(FAnimSequenceBoundsCache::MakeKey(Entry.Sequence, Entry.RootMotionMode, bCookedMirrored), CookedBounds[SequenceIndex]);
	}
}

void UAnimSequenceTransformProviderDataInstance::SeedBoundsFromParent()
{
	ConservativeBoundsSeed = SkinnedAsset ? SkinnedAsset->GetBounds() : FBoxSphereBounds(ForceInit);

	UAnimSequenceTransformProviderData* Parent = ParentProvider;
	if (!Parent)
	{
		return;
	}

	Parent->ConditionalPostLoad();
	if (Parent->IsCompiling() || Parent->SkinnedAsset != SkinnedAsset)
	{
		return;
	}

	if (Parent->CachedData.ConservativeBounds.SphereRadius > 0.0f)
	{
		ConservativeBoundsSeed = ConservativeBoundsSeed.SphereRadius > 0.0f
			? ConservativeBoundsSeed + Parent->CachedData.ConservativeBounds
			: Parent->CachedData.ConservativeBounds;
	}

	// Parity validation fits these poses on the GPU instead and compares each fit against the cooked sweep when it arrives.
	if (UE::AnimSequenceTransformProvider::Private::IsBoundsParityValidationEnabled())
	{
		return;
	}

	ForEachParentCookedBounds([this](const FAnimSequenceBoundsCacheKey& Key, const FBoxSphereBounds& Bounds)
	{
		BoundsCache.AddExactBounds(Key, Bounds);
	});
}

void UAnimSequenceTransformProviderDataInstance::CommitSequenceSlot(
	int32 SlotIndex,
	const FAnimSequenceTransformProviderSequence& Sequence,
	const FAnimSequenceSlotData& SlotData)
{
	verify(SequenceSlots.UpdateTrack(SlotIndex, SlotData));

	if (Sequences.Num() <= SlotIndex)
	{
		Sequences.SetNum(SlotIndex + 1);
	}

	Sequences[SlotIndex] = Sequence;
	UpdateRootMotionSlot(SlotIndex);

	MarkSequenceDataChanged();
}

FBoxSphereBounds UAnimSequenceTransformProviderDataInstance::GetProvisionalBoundsSeed() const
{
	return ConservativeBoundsSeed.SphereRadius > 0.0f
		? ConservativeBoundsSeed
		: (SkinnedAsset ? SkinnedAsset->GetBounds() : FBoxSphereBounds(ForceInit));
}

void UAnimSequenceTransformProviderDataInstance::MarkOwnerBoundsDirty()
{
	if (!CachedOwnerComponent)
	{
		CachedOwnerComponent = GetTypedOuter<UInstancedSkinnedMeshComponent>();
	}

	if (IsValid(CachedOwnerComponent))
	{
		CachedOwnerComponent->MarkAnimationBoundsDirty();
	}
}

void UAnimSequenceTransformProviderDataInstance::InitLayerPools(bool bMarkDirty)
{
	const int32 NumLayers = Layers.Num();
	check(NumLayers >= 1);

	TrackPools.Reserve(NumLayers);

	while (TrackPools.Num() < NumLayers)
	{
		FAnimSequenceTrackPool& Pool = TrackPools.Emplace_GetRef();

		if (TrackPools.Num() > 1)
		{
			Pool.InitFrom(TrackPools[0], [](int32)
			{
				return FAnimSequenceTrackPackedData{};
			});
		}
	}

	while (TrackPools.Num() > NumLayers)
	{
		TrackPools.Pop();
	}

	bTrackPoolsDirty = true;
	BuildBlendSpaceCaches();

	// The tracker copy starts empty; the pools are fully dirty, so the next submit activates every track in it.
	TrackerData = (bEnableBlendTracking || bEnableRootMotion) ? MakeUnique<FAnimSequenceTransformProviderRenderData>() : nullptr;
	if (bEnableRootMotion)
	{
		RootMotionState = MakePimpl<FAnimSequenceRootMotionState>();
		BuildRootMotionState();
	}
	else
	{
		RootMotionState = nullptr;
	}

	if (bMarkDirty)
	{
		MarkOwnerRenderStateDirty();
	}
}

bool UAnimSequenceTransformProviderDataInstance::IsValidTrackAndLayer(int32 TrackIndex, int32 LayerIndex) const
{
	return TrackPools.IsValidIndex(LayerIndex) && TrackPools[LayerIndex].IsActiveIndex(TrackIndex);
}

bool UAnimSequenceTransformProviderDataInstance::IsAdditiveCompatible(int32 LayerIndex, const UAnimationAsset* Animation) const
{
	if (!Layers.IsValidIndex(LayerIndex) || !Animation)
	{
		return false;
	}

	const bool bAdditiveLayer = Layers[LayerIndex].BlendMode == EAnimSequenceTransformProviderLayerBlendMode::Additive;
	return Animation->IsValidAdditive() == bAdditiveLayer;
}

void UAnimSequenceTransformProviderDataInstance::BuildBlendSpaceCaches()
{
	BlendSpaceCaches.SetNum(BlendSpaces.Num());

	for (int32 BlendSpaceIndex = 0; BlendSpaceIndex < BlendSpaces.Num(); BlendSpaceIndex++)
	{
		FBlendSpaceCache& Cache = BlendSpaceCaches[BlendSpaceIndex];
		Cache.bValid = false;
		Cache.SampleToSequenceIndex.Reset();
		Cache.SampleAnimations.Reset();
		Cache.SampleMirrored.Reset();

		const UBlendSpace* BlendSpace = BlendSpaces[BlendSpaceIndex].BlendSpace;
		if (!BlendSpace)
		{
			continue;
		}

		const TArray<FBlendSample>& Samples = BlendSpace->GetBlendSamples();
		Cache.SampleToSequenceIndex.SetNum(Samples.Num());
		Cache.SampleAnimations.SetNum(Samples.Num());
		Cache.SampleMirrored.SetNum(Samples.Num(), false);

		int32 NumSamplesFound = 0;

		for (int32 SampleIndex = 0; SampleIndex < Samples.Num(); SampleIndex++)
		{
			const UAnimSequence* SampleSequence = Cast<UAnimSequence>(Samples[SampleIndex].Animation);
			Cache.SampleToSequenceIndex[SampleIndex] = INDEX_NONE;
			Cache.SampleAnimations[SampleIndex] = Samples[SampleIndex].Animation;
			Cache.SampleMirrored[SampleIndex] = Samples[SampleIndex].bMirror;

			if (SampleSequence)
			{
				bool bFoundOtherMirrorState = false;
				bool bFoundMatchingMirrorState = false;

				// Blend spaces may only bind declared entries; user entries can be released underneath them.
				// The mirror state must match so the entry's bounds describe the sample's pose.
				for (int32 SequenceIndex = 0; SequenceIndex < Sequences.Num(); SequenceIndex++)
				{
					if (!SequenceSlots.IsActiveIndex(SequenceIndex) || SequenceSlots.GetData(SequenceIndex).bUserAllocated)
					{
						continue;
					}

					if (Sequences[SequenceIndex].Sequence == SampleSequence && Sequences[SequenceIndex].bMirrored != Samples[SampleIndex].bMirror)
					{
						bFoundOtherMirrorState = true;
						continue;
					}

					if (Sequences[SequenceIndex].Sequence == SampleSequence)
					{
						bFoundMatchingMirrorState = true;

						// Samples pack the index into 16 bits, so anything beyond that cannot be addressed.
						if (SequenceIndex > FAnimSequenceTrackPackedData::MaxBlendSpaceSampleSequenceIndex)
						{
							UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: blend space '%ls' sample resolves to sequence %d which exceeds the %d packed sample limit.",
								*BlendSpace->GetPathName(), SequenceIndex, FAnimSequenceTrackPackedData::MaxBlendSpaceSampleSequenceIndex);
							break;
						}

						Cache.SampleToSequenceIndex[SampleIndex] = SequenceIndex;
						NumSamplesFound++;
						break;
					}
				}

				if (!bFoundMatchingMirrorState && bFoundOtherMirrorState)
				{
					UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: blend space '%ls' sample %d uses sequence '%ls' %ls, but instance '%ls' only declares it %ls.",
						*BlendSpace->GetPathName(), SampleIndex, *SampleSequence->GetName(),
						Samples[SampleIndex].bMirror ? TEXT("mirrored") : TEXT("unmirrored"),
						*GetPathName(),
						Samples[SampleIndex].bMirror ? TEXT("unmirrored") : TEXT("mirrored"));
				}
			}
		}

		Cache.bValid = !Samples.IsEmpty() && NumSamplesFound == Samples.Num();
	}
}

bool UAnimSequenceTransformProviderDataInstance::IsBlendSpaceResolved(int32 BlendSpaceIndex) const
{
	const UBlendSpace* BlendSpace = BlendSpaces.IsValidIndex(BlendSpaceIndex) ? BlendSpaces[BlendSpaceIndex].BlendSpace.Get() : nullptr;
	if (!BlendSpace || !BlendSpaceCaches.IsValidIndex(BlendSpaceIndex) || !BlendSpaceCaches[BlendSpaceIndex].bValid)
	{
		return false;
	}

	// The cache is built from the samples at snapshot time; edits since then invalidate it.
	const FBlendSpaceCache& Cache = BlendSpaceCaches[BlendSpaceIndex];
	const TArray<FBlendSample>& Samples = BlendSpace->GetBlendSamples();
	if (Samples.Num() != Cache.SampleAnimations.Num() || Samples.Num() != Cache.SampleMirrored.Num())
	{
		return false;
	}

	for (int32 SampleIndex = 0; SampleIndex < Samples.Num(); ++SampleIndex)
	{
		if (Cache.SampleAnimations[SampleIndex].Get() != Samples[SampleIndex].Animation
			|| Cache.SampleMirrored[SampleIndex] != Samples[SampleIndex].bMirror)
		{
			return false;
		}
	}

	return true;
}

FAnimSequenceTrackPackedData UAnimSequenceTransformProviderDataInstance::ResolvePendingBlendSpace(const FAnimSequenceTrackPackedData& Data, double AnchorTime) const
{
	FAnimSequenceTrackPackedData Resolved = Data;
	if (!ResolveBlendSpaceSamples(Resolved))
	{
		return Data;
	}

	UE::AnimSequenceTrack::ReanchorBlendSpace(Resolved, Data, AnchorTime, [this](uint16 SequenceIndex)
	{
		return GetSequencePlayLength(SequenceIndex);
	});
	return Resolved;
}

bool UAnimSequenceTransformProviderDataInstance::ResolveBlendSpaceSamples(FAnimSequenceTrackPackedData& Data) const
{
	const uint8 BlendSpaceIndex = Data.GetBlendSpaceIndex();
	if (!IsBlendSpaceResolved(BlendSpaceIndex))
	{
		return false;
	}

	const FBlendSpaceCache& Cache = BlendSpaceCaches[BlendSpaceIndex];
	const UBlendSpace* BlendSpace = BlendSpaces[BlendSpaceIndex].BlendSpace.Get();

	const FVector2f Position = Data.GetBlendSpacePosition();
	TArray<FBlendSampleData> SampleResults;
	int32 TriangulationIndex = 0;
	BlendSpace->GetSamplesFromBlendInput(FVector(Position.X, Position.Y, 0.0f), SampleResults, TriangulationIndex, false);

	if (SampleResults.IsEmpty())
	{
		return false;
	}

	const int32 NumSamples = FMath::Min(SampleResults.Num(), 3);
	Data.SetNumSamples(NumSamples);
	Data.SetLegacyCycleLength(BlendSpace->bUseLegacySamplePointAnimationLengthCalculations);

	for (int32 SampleIndex = 0; SampleIndex < NumSamples; SampleIndex++)
	{
		const FBlendSampleData& Sample = SampleResults[SampleIndex];
		const int32 BlendSampleIndex = Sample.SampleDataIndex;

		if (!Cache.SampleToSequenceIndex.IsValidIndex(BlendSampleIndex))
		{
			return false;
		}

		const uint16 SequenceIndex = Cache.SampleToSequenceIndex[BlendSampleIndex];
		Data.SetSampleData(SampleIndex, SequenceIndex, FFloat16(Sample.GetClampedWeight()));
	}

	return true;
}

void UAnimSequenceTransformProviderDataInstance::InitializeLoadedTracks(double AnchorTime)
{
	if (!bNeedsPostLoadInit)
	{
		return;
	}

	for (FAnimSequenceTrackPool& Pool : TrackPools)
	{
		Pool.EnumerateActiveTracks([this, &Pool, AnchorTime](int32 TrackIndex)
		{
			FAnimSequenceTrackPackedData& Data = Pool.GetData(TrackIndex);
			Data.PostLoad(AnchorTime);
			if (Data.IsBlendSpace())
			{
				Data = ResolvePendingBlendSpace(Data, AnchorTime);
			}
			Pool.SetDirty(TrackIndex);
		});
	}

	bNeedsPostLoadInit = false;
}

void UAnimSequenceTransformProviderDataInstance::SubmitChanges()
{
	check(RenderData);

	// SubmitChanges is called during the ISKM instance data update. Guard against multiple concurrent updates.
	UE::TScopeLock Lock(SubmitChangesMutex);

	check(TrackPools.Num() == Layers.Num());
	CompleteSequenceReleaseFence();

	const double AnchorTime = GetPreviousWorldTime();

	InitializeLoadedTracks(AnchorTime);

	const int32 NumLayers = Layers.Num();

	bool bAnyDirty = bTrackPoolsDirty || SequenceSlots.GetNumDirtyTracks() > 0;
	for (const FAnimSequenceTrackPool& Pool : TrackPools)
	{
		bAnyDirty |= Pool.GetNumDirtyTracks() > 0;
	}

	if (bAnyDirty)
	{
		FAnimSequenceSlotPool::FPatch SlotPatch = SequenceSlots.Finalize();

		TArray<FAnimSequenceTransformProviderRenderSequence> SlotEntries;
		SlotEntries.Reserve(SlotPatch.ActivateOps.Num());

		for (FAnimSequenceSlotPool::FPatch::FActivateOp& Op : SlotPatch.ActivateOps)
		{
			const FAnimSequenceTransformProviderSequence& Source = Sequences[Op.Index];
			const FAnimSequenceSlotData& SlotData = SequenceSlots.GetData(Op.Index);

			FAnimSequenceTransformProviderRenderSequence& Entry = SlotEntries.AddDefaulted_GetRef();
			Entry.Sequence = Source.Sequence;
			Entry.PlayRate = Source.PlayRate;
			Entry.Position = Source.Position;
			Entry.RootMotionMode = Source.RootMotionMode;
			Entry.bMirrored = Source.bMirrored;
			FillRenderSequenceBounds(Entry, SlotData);
			Entry.BoundsRevision = BoundsRevision;
		}

		TArray<FAnimSequenceTrackPool::FPatch> Patches;
		Patches.SetNumZeroed(NumLayers);

		TArray<FAnimSequenceTransformProviderRenderLayer> PatchLayers;
		PatchLayers.SetNum(NumLayers);

		for (int32 LayerIndex = 0; LayerIndex < NumLayers; LayerIndex++)
		{
			Patches[LayerIndex] = TrackPools[LayerIndex].Finalize([](FAnimSequenceTrackPackedData& Data)
			{
				Data.ResetPatchFlags();
			});

			PatchLayers[LayerIndex].Layer  = Layers[LayerIndex];
			PatchLayers[LayerIndex].Weight = Layers[LayerIndex].Weight;
		}

		bTrackPoolsDirty = false;

		if (TrackerData)
		{
			TArray<FAnimSequenceTrackPool::FPatch> TrackerPatches = Patches;
			TArray<FAnimSequenceTransformProviderRenderLayer> TrackerLayers = PatchLayers;
			TrackerData->Patch(MoveTemp(TrackerPatches), MoveTemp(TrackerLayers), AnchorTime);

			// Mirrors the renderer: the patch is followed by an evaluation of this frame.
			TrackerData->BeginEvaluation(GetWorldTime(), GFrameCounter);
		}

		const uint64 Serial = ++SubmitSerial;

		// Released slots include those reallocated since, which the patch reports as activations.
		TArray<int32> ReleasedSlots;
#if !UE_BUILD_SHIPPING
		ReleasedSlots = MoveTemp(SequenceSlotsReleasedSinceSubmit);
		ReleasedSlots.Reserve(ReleasedSlots.Num() + SlotPatch.DeactivateOps.Num());
		for (const FAnimSequenceSlotPool::FPatch::FDeactivateOp& Op : SlotPatch.DeactivateOps)
		{
			ReleasedSlots.AddUnique(static_cast<int32>(Op.Index));
		}
#endif

		ENQUEUE_RENDER_COMMAND(AnimSequenceDataInstanceSubmit)(
			[
				  &RenderData  = *RenderData
				, SlotPatch    = MoveTemp(SlotPatch)
				, SlotEntries  = MoveTemp(SlotEntries)
				, Patches      = MoveTemp(Patches)
				, InLayers     = MoveTemp(PatchLayers)
				, ReleasedSlots = MoveTemp(ReleasedSlots)
				, AnchorTime
				, Serial
			](FRHICommandList&) mutable
		{
			RenderData.PatchSequenceSlots(SlotPatch, SlotEntries);
			RenderData.Patch(MoveTemp(Patches), MoveTemp(InLayers), AnchorTime);

#if !UE_BUILD_SHIPPING
			for (const int32 SlotIndex : ReleasedSlots)
			{
				const FAnimSequenceTrackBlendState* BlendState = RenderData.FindBlendFromSequence(SlotIndex, GFrameCounterRenderThread);
				ensureMsgf(!BlendState, TEXT("ASTP: sequence slot %d released while track %u layer %u blends from it"),
					SlotIndex, BlendState ? BlendState->TrackIndex : 0u, BlendState ? uint32(BlendState->LayerIndex) : 0u);
			}
#endif
			RenderData.AppliedSubmitSerial.store(Serial, std::memory_order_release);
		});

		SignalSequenceReleaseFence();
	}
}

void UAnimSequenceTransformProviderDataInstance::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);
	Ar.UsingCustomVersion(FUE5MainStreamObjectVersion::GUID);
	Super::Serialize(Ar);

	if (Ar.CustomVer(FFortniteMainBranchObjectVersion::GUID) >= FFortniteMainBranchObjectVersion::AnimSequenceTransformProviderLayers)
	{
		int32 NumLayers = TrackPools.Num();
		Ar << NumLayers;

		if (Ar.IsLoading())
		{
			TrackPools.SetNum(NumLayers);
		}

		for (int32 LayerIndex = 0; LayerIndex < NumLayers; LayerIndex++)
		{
			TrackPools[LayerIndex].Serialize(Ar);
		}
	}
	else
	{
		FAnimSequenceTrackPool LegacyPool;
		LegacyPool.Serialize(Ar);

		TrackPools.SetNum(1);
		TrackPools[0] = MoveTemp(LegacyPool);
	}

	if (Ar.CustomVer(FUE5MainStreamObjectVersion::GUID) >= FUE5MainStreamObjectVersion::AnimSequenceTransformProviderSequenceSlots)
	{
		SequenceSlots.Serialize(Ar);

		// Transaction archives omit the runtime counter. Other in-place restores must not roll it back
		// while an earlier render-thread bounds request may still be in flight.
		if (!Ar.IsTransacting())
		{
			uint32 SerializedNextBoundsGeneration = BoundsCache.GetNextGeneration();
			Ar << SerializedNextBoundsGeneration;
			if (Ar.IsLoading())
			{
				BoundsCache.RestoreNextGeneration(SerializedNextBoundsGeneration);
			}
		}
	}
	else if (Ar.IsLoading())
	{
		SequenceSlots.Empty();
		for (int32 SequenceIndex = 0; SequenceIndex < Sequences.Num(); ++SequenceIndex)
		{
			// Bounds are seeded after the snapshot dependencies finish loading.
			FAnimSequenceSlotData SlotData;
			SlotData.bUserAllocated = false;
			SequenceSlots.AllocateTrack(SlotData);
		}
	}
	else
	{
		checkf(false, TEXT("AnimSequenceTransformProvider: cannot save an instance below the sequence slot version."));
	}

	if (Ar.IsLoading())
	{
		bNeedsPostLoadInit = true;
	}
}

void UAnimSequenceTransformProviderDataInstance::PostLoad()
{
	Super::PostLoad();

	if (SkinnedAsset)
	{
		SkinnedAsset->ConditionalPostLoad();
	}

	RebuildSnapshotDerivedState();
}

void UAnimSequenceTransformProviderDataInstance::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);
	CachedOwnerComponent = nullptr;
	PendingBoundsResults.Reset();
	WorldTickEndHandle.Reset();
	RebuildSnapshotDerivedState();
}

#if WITH_EDITOR
void UAnimSequenceTransformProviderDataInstance::RebuildEditedSnapshot()
{
	CachedOwnerComponent = nullptr;
	PendingBoundsResults.Reset();
	RebuildSnapshotDerivedState();
	MarkOwnerRenderStateDirty();
	MarkOwnerBoundsDirty();
}

void UAnimSequenceTransformProviderDataInstance::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	RebuildEditedSnapshot();
}
#endif

void UAnimSequenceTransformProviderDataInstance::RefreshSnapshotSequenceBounds()
{
	const FAnimSequenceBoundsCache::FContext Context = MakeBoundsContext();
	SequenceSlots.EnumerateActiveTracks([this, &Context](int32 SequenceIndex)
	{
		FAnimSequenceSlotData SlotData = SequenceSlots.GetData(SequenceIndex);
		if (Sequences.IsValidIndex(SequenceIndex))
		{
			BoundsCache.ResolveSlot(SlotData, Sequences[SequenceIndex], Context);
		}
		else
		{
			SlotData.Bounds = FAnimSequenceSlotBounds();
			SlotData.OppositeMirrorBounds = FAnimSequenceSlotBounds();
		}

		SequenceSlots.UpdateTrack(SequenceIndex, SlotData);
	});

	RebuildSequenceSlotSummary();
}

///////////////////////////////////////////////////////////////////////////////////////////////////

void UAnimSequenceTransformProviderDataInstance::SetLayerWeight(int32 TrackIndex, int32 LayerIndex, float Weight)
{
	if (!IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		return;
	}

	TrackPools[LayerIndex].GetData(TrackIndex).SetLayerWeight(FMath::Clamp(Weight, 0.0f, 1.0f));
	TrackPools[LayerIndex].SetDirty(TrackIndex);
	MarkOwnerRenderStateDirty();
}

float UAnimSequenceTransformProviderDataInstance::GetLayerWeight(int32 TrackIndex, int32 LayerIndex) const
{
	if (!IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		return 1.0f;
	}

	return TrackPools[LayerIndex].GetData(TrackIndex).GetLayerWeight();
}

///////////////////////////////////////////////////////////////////////////////////////////////////

bool UAnimSequenceTransformProviderDataInstance::IsValidSequenceInput(const UAnimSequence* Sequence, const FBoxSphereBounds& Bounds) const
{
	if (!IsValid(Sequence) || Bounds.ContainsNaN() || Bounds.SphereRadius <= 0.0f)
	{
		return false;
	}

	const USkeleton* SourceSkeleton = Sequence->GetSkeleton();
	const USkeleton* TargetSkeleton = SkinnedAsset ? SkinnedAsset->GetSkeleton() : nullptr;
	if (!SourceSkeleton || !TargetSkeleton || (SourceSkeleton != TargetSkeleton && !UE::Anim::FSkeletonRemappingRegistry::Get().GetRemapping(SourceSkeleton, TargetSkeleton).IsValid()))
	{
		UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: rejected sequence '%ls' due to incompatible skeletons (source '%ls', target '%ls').",
			*Sequence->GetPathName(),
			SourceSkeleton ? *SourceSkeleton->GetPathName() : TEXT("None"),
			TargetSkeleton ? *TargetSkeleton->GetPathName() : TEXT("None"));
		return false;
	}

	return true;
}

int32 UAnimSequenceTransformProviderDataInstance::AllocateSequence(const FAnimSequenceTransformProviderSequence& Sequence)
{
	FAnimSequenceSlotData SlotData;
	SlotData.bUserAllocated = true;
	if (!BoundsCache.ResolveSlot(SlotData, Sequence, MakeBoundsContext())
		|| !IsValidSequenceInput(Sequence.Sequence, SlotData.Bounds.GetBounds()))
	{
		return INDEX_NONE;
	}

	const int32 SlotIndex = SequenceSlots.AllocateTrack(SlotData);

	if (SlotIndex > FAnimSequenceTrackPackedData::MaxSequenceIndex)
	{
		UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: sequence slot %d exceeds the %d packed track limit on instance '%ls'.",
			SlotIndex, FAnimSequenceTrackPackedData::MaxSequenceIndex, *GetPathName());
		SequenceSlots.DeallocateTrack(SlotIndex);
		return INDEX_NONE;
	}

	CommitSequenceSlot(SlotIndex, Sequence, SlotData);
	return SlotIndex;
}

bool UAnimSequenceTransformProviderDataInstance::AllocateSequenceAt(
	int32 SlotIndex,
	const FAnimSequenceTransformProviderSequence& Sequence)
{
	if (SlotIndex < 0 || SlotIndex > FAnimSequenceTrackPackedData::MaxSequenceIndex || SequenceSlots.IsActiveIndex(SlotIndex))
	{
		return false;
	}

	FAnimSequenceSlotData SlotData;
	SlotData.bUserAllocated = true;
	if (!BoundsCache.ResolveSlot(SlotData, Sequence, MakeBoundsContext())
		|| !IsValidSequenceInput(Sequence.Sequence, SlotData.Bounds.GetBounds()))
	{
		return false;
	}

	if (SequenceSlots.AllocateTrackAt(SlotIndex, SlotData) == INDEX_NONE)
	{
		return false;
	}

	CommitSequenceSlot(SlotIndex, Sequence, SlotData);
	return true;
}

bool UAnimSequenceTransformProviderDataInstance::SetSequence(
	int32 SlotIndex,
	const FAnimSequenceTransformProviderSequence& Sequence)
{
	if (!IsSequenceSlotActive(SlotIndex) || !SequenceSlots.GetData(SlotIndex).bUserAllocated)
	{
		return false;
	}

	FAnimSequenceSlotData SlotData;
	SlotData.bUserAllocated = true;
	if (!BoundsCache.ResolveSlot(SlotData, Sequence, MakeBoundsContext())
		|| !IsValidSequenceInput(Sequence.Sequence, SlotData.Bounds.GetBounds()))
	{
		return false;
	}

	QueueSequenceRelease(SlotIndex);
	CommitSequenceSlot(SlotIndex, Sequence, SlotData);
	return true;
}

bool UAnimSequenceTransformProviderDataInstance::DeallocateSequence(int32 SlotIndex)
{
	if (!IsSequenceSlotActive(SlotIndex) || !SequenceSlots.GetData(SlotIndex).bUserAllocated)
	{
		return false;
	}

#if !UE_BUILD_SHIPPING
	for (int32 LayerIndex = 0; LayerIndex < TrackPools.Num(); ++LayerIndex)
	{
		const FAnimSequenceTrackPool& Pool = TrackPools[LayerIndex];
		for (int32 TrackIndex = 0; TrackIndex < Pool.GetNumTracks(); ++TrackIndex)
		{
			if (Pool.IsActiveIndex(TrackIndex))
			{
				ensureMsgf(Pool.GetData(TrackIndex).GetSequenceIndex() != SlotIndex,
					TEXT("ASTP: sequence slot %d released while set on track %d layer %d"), SlotIndex, TrackIndex, LayerIndex);
			}
		}
	}

	SequenceSlotsReleasedSinceSubmit.Add(SlotIndex);
#endif

	QueueSequenceRelease(SlotIndex);
	Sequences[SlotIndex] = FAnimSequenceTransformProviderSequence();
	SequenceSlots.DeallocateTrack(SlotIndex);
	UpdateRootMotionSlot(SlotIndex);

	MarkSequenceDataChanged();
	return true;
}

void UAnimSequenceTransformProviderDataInstance::QueueSequenceRelease(int32 SlotIndex)
{
	if (UAnimSequence* OutgoingSequence = Sequences[SlotIndex].Sequence)
	{
		PendingSequenceReleases.Add(OutgoingSequence);
	}
}

void UAnimSequenceTransformProviderDataInstance::SignalSequenceReleaseFence()
{
	if (PendingSequenceReleases.Num() > 0)
	{
		// Only the entries queued so far are released by the command enqueued above. Entries
		// queued later must wait for a subsequent submit.
		FencedReleaseCount = PendingSequenceReleases.Num();
		FencedReleaseSerial = SubmitSerial;
	}
}

void UAnimSequenceTransformProviderDataInstance::CompleteSequenceReleaseFence()
{
	if (FencedReleaseCount > 0 && RenderData->AppliedSubmitSerial.load(std::memory_order_acquire) >= FencedReleaseSerial)
	{
		PendingSequenceReleases.RemoveAt(0, FencedReleaseCount);
		FencedReleaseCount = 0;
	}
}

void UAnimSequenceTransformProviderDataInstance::SetMirrorDataTable(UMirrorDataTable* InMirrorDataTable)
{
	if (MirrorDataTable == InMirrorDataTable)
	{
		return;
	}

	MirrorDataTable = InMirrorDataTable;
	BuildRootMotionState();
	RebuildSnapshotBounds();
	MarkOwnerBoundsDirty();
	RecreateOwnerRenderState();
}

int32 UAnimSequenceTransformProviderDataInstance::AllocateTrack()
{
	check(!TrackPools.IsEmpty());
	FAnimSequenceTrackPackedData DefaultData{};
	const int32 TrackIndex = TrackPools[0].AllocateTrack(DefaultData);

	if (TrackIndex != INDEX_NONE)
	{
		for (int32 LayerIndex = 1; LayerIndex < TrackPools.Num(); LayerIndex++)
		{
			TrackPools[LayerIndex].AllocateTrackAt(TrackIndex, DefaultData);
		}
		MarkOwnerRenderStateDirty();
	}

	return TrackIndex;
}

bool UAnimSequenceTransformProviderDataInstance::SetTrackMirrored(int32 TrackIndex, bool bMirrored)
{
	if (bMirrored && (!bEnablePoseMirroring || !CanMirror()))
	{
		return false;
	}

	if (TrackPools.IsEmpty() || !TrackPools[0].IsActiveIndex(TrackIndex))
	{
		return false;
	}

	// Only the base layer's pose mirror state is evaluated.
	FAnimSequenceTrackPool& BasePool = TrackPools[0];
	BasePool.GetData(TrackIndex).SetPoseMirrored(bMirrored);
	BasePool.SetDirty(TrackIndex);

	MarkOwnerRenderStateDirty();
	return true;
}

bool UAnimSequenceTransformProviderDataInstance::IsTrackMirrored(int32 TrackIndex) const
{
	return !TrackPools.IsEmpty()
		&& TrackPools[0].IsActiveIndex(TrackIndex)
		&& TrackPools[0].GetData(TrackIndex).IsPoseMirrored();
}

bool UAnimSequenceTransformProviderDataInstance::DeallocateTrack(int32 TrackIndex)
{
	bool bDeallocated = false;

	for (FAnimSequenceTrackPool& Pool : TrackPools)
	{
		bDeallocated |= Pool.DeallocateTrack(TrackIndex);
	}

	if (bDeallocated)
	{
		MarkOwnerRenderStateDirty();
	}

	return bDeallocated;
}

bool UAnimSequenceTransformProviderDataInstance::SetAutoPlayData(int32 TrackIndex, int32 LayerIndex, const FAnimSequenceTrackAutoPlayData& Data)
{
	if (!TrackPools.IsValidIndex(LayerIndex) ||
		!IsSequenceValid(Data.SequenceIndex) ||
		!IsAdditiveCompatible(LayerIndex, Sequences[Data.SequenceIndex].Sequence))
	{
		return false;
	}

	FAnimSequenceTrackPool& Pool = TrackPools[LayerIndex];

	if (Pool.IsActiveIndex(TrackIndex))
	{
		if (Pool.UpdateTrack(TrackIndex, FAnimSequenceTrackPackedData::Pack(Data, GetPreviousWorldTime())))
		{
			MarkOwnerRenderStateDirty();
			return true;
		}
	}

	return false;
}

bool UAnimSequenceTransformProviderDataInstance::SetManualData(int32 TrackIndex, int32 LayerIndex, const FAnimSequenceTrackManualData& Data)
{
	if (!TrackPools.IsValidIndex(LayerIndex) ||
		!IsSequenceValid(Data.SequenceIndex) ||
		!IsAdditiveCompatible(LayerIndex, Sequences[Data.SequenceIndex].Sequence))
	{
		return false;
	}

	FAnimSequenceTrackPool& Pool = TrackPools[LayerIndex];

	if (Pool.IsActiveIndex(TrackIndex))
	{
		if (Pool.UpdateTrack(TrackIndex, FAnimSequenceTrackPackedData::Pack(Data, GetSequencePlayLength(Data.SequenceIndex))))
		{
			MarkOwnerRenderStateDirty();
			return true;
		}
	}

	return false;
}

bool UAnimSequenceTransformProviderDataInstance::SetPlayRate(int32 TrackIndex, int32 LayerIndex, float PlayRate)
{
	if (!IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		return false;
	}

	FAnimSequenceTrackPackedData& Data = TrackPools[LayerIndex].GetData(TrackIndex);
	if (Data.IsAutoPlay() || Data.IsBlendSpace())
	{
		Data.SetPlayRate(PlayRate, GetPreviousWorldTime());
		TrackPools[LayerIndex].SetDirty(TrackIndex);
		MarkOwnerRenderStateDirty();
		return true;
	}

	return false;
}

float UAnimSequenceTransformProviderDataInstance::GetPlayRate(int32 TrackIndex, int32 LayerIndex) const
{
	if (IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		return TrackPools[LayerIndex].GetData(TrackIndex).GetPlayRate();
	}

	return 1.0f;
}

void UAnimSequenceTransformProviderDataInstance::DirtyTrackLayer(int32 TrackIndex, int32 LayerIndex)
{
	if (!IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		return;
	}

	TrackPools[LayerIndex].SetDirty(TrackIndex);
	MarkOwnerRenderStateDirty();
}

bool UAnimSequenceTransformProviderDataInstance::SetLoopMode(int32 TrackIndex, int32 LayerIndex, EAnimSequenceTrackLoopMode LoopMode)
{
	if (!IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		return false;
	}

	FAnimSequenceTrackPackedData& Data = TrackPools[LayerIndex].GetData(TrackIndex);
	const float Length = Data.IsBlendSpace()
		? UE::AnimSequenceTrack::GetBlendSpaceCycleLength(Data, [this](uint16 SequenceIndex) { return GetSequencePlayLength(SequenceIndex); })
		: GetSequencePlayLength(Data.GetSequenceIndex());
	Data.SetLoopMode(LoopMode, GetPreviousWorldTime(), Length);
	TrackPools[LayerIndex].SetDirty(TrackIndex);
	MarkOwnerRenderStateDirty();
	return true;
}

EAnimSequenceTrackLoopMode UAnimSequenceTransformProviderDataInstance::GetLoopMode(int32 TrackIndex, int32 LayerIndex) const
{
	if (IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		return TrackPools[LayerIndex].GetData(TrackIndex).GetLoopMode();
	}

	return EAnimSequenceTrackLoopMode::Loop;
}

int32 UAnimSequenceTransformProviderDataInstance::GetSequenceIndex(int32 TrackIndex, int32 LayerIndex) const
{
	if (IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		return TrackPools[LayerIndex].GetData(TrackIndex).GetSequenceIndex();
	}

	return INDEX_NONE;
}

EAnimSequenceTrackMode UAnimSequenceTransformProviderDataInstance::GetTrackMode(int32 TrackIndex, int32 LayerIndex) const
{
	if (!IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		return EAnimSequenceTrackMode::Manual;
	}

	const FAnimSequenceTrackPackedData& Data = TrackPools[LayerIndex].GetData(TrackIndex);

	if (Data.IsBlendSpace())
	{
		return EAnimSequenceTrackMode::BlendSpace;
	}
	if (Data.IsAutoPlay())
	{
		return EAnimSequenceTrackMode::AutoPlay;
	}
	return EAnimSequenceTrackMode::Manual;
}

FAnimSequenceTrackPosition UAnimSequenceTransformProviderDataInstance::GetPosition(int32 TrackIndex, int32 LayerIndex) const
{
	if (!IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		return {};
	}

	const FAnimSequenceTrackPackedData& Request = TrackPools[LayerIndex].GetData(TrackIndex);
	const FAnimSequenceTrackRenderPool* TrackerPool = (TrackerData && TrackerData->GetLayers().IsValidIndex(LayerIndex))
		? &TrackerData->GetLayers()[LayerIndex].Tracks
		: nullptr;

	if (!TrackerPool)
	{
		// No tracker. Return position with Source = Target and no blend info.
		FAnimSequenceTrackPosition Result;
		Result.TargetPosition = DeriveRequestPosition(Request, GetWorldTime());
		Result.SourcePosition = Result.TargetPosition;
		return Result;
	}

	FTrackLayerState State;
	ResolveTrackLayerState(TrackIndex, LayerIndex, GetPreviousWorldTime(), State);
	return DerivePosition(*State.Target, State.BlendState, GetWorldTime());
}

void UAnimSequenceTransformProviderDataInstance::ResolveTrackLayerState(int32 TrackIndex, int32 LayerIndex, double AnchorTime, FTrackLayerState& OutState) const
{
	check(TrackerData);

	const FAnimSequenceTrackPool& Pool = TrackPools[LayerIndex];
	const FAnimSequenceTrackRenderPool* TrackerPool = TrackerData->GetLayers().IsValidIndex(LayerIndex) ? &TrackerData->GetLayers()[LayerIndex].Tracks : nullptr;
	const bool bTrackerActive = TrackerPool && TrackerPool->IsActiveIndex(TrackIndex);
	const bool bDirty = Pool.IsDirtyIndex(TrackIndex);
	const FAnimSequenceTrackPackedData* SubmittedTarget = bTrackerActive ? &TrackerPool->GetData(TrackIndex).GetTarget() : nullptr;
	const FAnimSequenceTrackBlendState* SubmittedBlendState = bTrackerActive ? TrackerData->FindBlendState(TrackIndex, LayerIndex) : nullptr;

	if (bTrackerActive && !bDirty)
	{
		OutState.Target = SubmittedTarget;
		OutState.BlendState = SubmittedBlendState;
		OutState.PreviousTarget = nullptr;
		return;
	}

	const FAnimSequenceTrackPackedData& PoolRequest = Pool.GetData(TrackIndex);
	OutState.PreviewBlendState = UE::AnimSequenceTrack::MakeTransitionBlendState(
		PoolRequest,
		SubmittedTarget,
		SubmittedBlendState,
		AnchorTime,
		CVarAnimSequenceTransformProviderBlending.GetValueOnAnyThread());
	OutState.Target = &PoolRequest;
	OutState.BlendState = OutState.PreviewBlendState.GetPtrOrNull();
	OutState.PreviousTarget = SubmittedTarget;
}

FAnimSequenceTrackPosition UAnimSequenceTransformProviderDataInstance::DerivePosition(const FAnimSequenceTrackPackedData& Target, const FAnimSequenceTrackBlendState* BlendState, double WorldTime) const
{
	FAnimSequenceTrackPosition Result;
	Result.TargetPosition = DeriveRequestPosition(Target, WorldTime);
	Result.SourcePosition = Result.TargetPosition;
	if (!BlendState)
	{
		return Result;
	}

	Result.BlendTime = BlendState->Duration.GetFloat();
	const float BlendWeight = UE::AnimSequenceTrack::GetBlendWeight(true, BlendState->StartTime, Result.BlendTime, WorldTime, false);
	if (BlendWeight > 0.0f && BlendWeight < 1.0f)
	{
		Result.SourcePosition = DeriveRequestPosition(BlendState->Source, WorldTime);
		Result.BlendWeight = BlendWeight;
	}

	return Result;
}

float UAnimSequenceTransformProviderDataInstance::DeriveRequestPosition(const FAnimSequenceTrackPackedData& Request, double WorldTime) const
{
	if (Request.IsBlendSpace())
	{
		// Blend space has no single sequence, return raw time.
		return static_cast<float>(Request.GetTimePosition(WorldTime));
	}

	const int32 SequenceIndex = Request.GetSequenceIndex();
	if (!Sequences.IsValidIndex(SequenceIndex))
	{
		return 0.0f;
	}

	return FAnimSequenceTrackPackedData::WrapPosition(Request.GetLoopMode(), Request.GetTimePosition(WorldTime), GetSequencePlayLength(SequenceIndex));
}

bool UAnimSequenceTransformProviderDataInstance::SetBlendSpaceData(int32 TrackIndex, int32 LayerIndex, const FAnimSequenceTrackBlendSpaceData& InData)
{
	if (!IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		return false;
	}

	const int32 BlendSpaceIndex = InData.BlendSpaceIndex;
	if (BlendSpaceIndex > FAnimSequenceTrackPackedData::MaxBlendSpaceIndex)
	{
		UE_LOGF(LogAnimation, Warning, "AnimSequenceTransformProvider: blend space index %d exceeds the %d packed limit on instance '%ls'.",
			BlendSpaceIndex, FAnimSequenceTrackPackedData::MaxBlendSpaceIndex, *GetPathName());
		return false;
	}

	if (!BlendSpaces.IsValidIndex(BlendSpaceIndex)
		|| !BlendSpaceCaches.IsValidIndex(BlendSpaceIndex)
		|| !IsAdditiveCompatible(LayerIndex, BlendSpaces[BlendSpaceIndex].BlendSpace))
	{
		return false;
	}

	FAnimSequenceTrackPackedData PackedData = FAnimSequenceTrackPackedData::Pack(InData, GetPreviousWorldTime());
	if (!ResolveBlendSpaceSamples(PackedData))
	{
		return false;
	}

	TrackPools[LayerIndex].UpdateTrack(TrackIndex, PackedData);
	MarkOwnerRenderStateDirty();
	return true;
}

bool UAnimSequenceTransformProviderDataInstance::SetBlendSpacePosition(int32 TrackIndex, int32 LayerIndex, FVector2f Position)
{
	if (!IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		return false;
	}

	FAnimSequenceTrackPackedData& Data = TrackPools[LayerIndex].GetData(TrackIndex);
	if (!Data.IsBlendSpace())
	{
		return false;
	}

	Data.SetBlendSpacePosition(Position);
	Data = ResolvePendingBlendSpace(Data, GetPreviousWorldTime());
	TrackPools[LayerIndex].SetDirty(TrackIndex);
	MarkOwnerRenderStateDirty();
	return true;
}

bool UAnimSequenceTransformProviderDataInstance::SetManualPosition(int32 TrackIndex, int32 LayerIndex, float Position)
{
	if (!IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		return false;
	}

	FAnimSequenceTrackPackedData& Data = TrackPools[LayerIndex].GetData(TrackIndex);
	if (!Data.IsManual())
	{
		return false;
	}

	const int32 SeqIndex = Data.GetSequenceIndex();
	if (SeqIndex == INDEX_NONE || !Sequences.IsValidIndex(SeqIndex))
	{
		return false;
	}

	Data.SetManualPosition(FAnimSequenceTrackPackedData::WrapPosition(Data.GetLoopMode(), Position, GetSequencePlayLength(SeqIndex)));
	TrackPools[LayerIndex].SetDirty(TrackIndex);
	MarkOwnerRenderStateDirty();
	return true;
}

FVector2f UAnimSequenceTransformProviderDataInstance::GetBlendSpacePosition(int32 TrackIndex, int32 LayerIndex) const
{
	if (IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		const FAnimSequenceTrackPackedData& PackedData = TrackPools[LayerIndex].GetData(TrackIndex);
		if (PackedData.IsBlendSpace())
		{
			return PackedData.GetBlendSpacePosition();
		}
	}

	return FVector2f::ZeroVector;
}

int32 UAnimSequenceTransformProviderDataInstance::GetBlendSpaceIndex(int32 TrackIndex, int32 LayerIndex) const
{
	if (!IsValidTrackAndLayer(TrackIndex, LayerIndex))
	{
		return INDEX_NONE;
	}

	const FAnimSequenceTrackPackedData& Data = TrackPools[LayerIndex].GetData(TrackIndex);
	if (!Data.IsBlendSpace())
	{
		return INDEX_NONE;
	}

	return TrackPools[LayerIndex].GetData(TrackIndex).GetBlendSpaceIndex();
}

#undef LOCTEXT_NAMESPACE
