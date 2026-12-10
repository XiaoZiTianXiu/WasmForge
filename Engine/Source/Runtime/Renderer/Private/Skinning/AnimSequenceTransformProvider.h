// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AnimSequenceTransformProviderData.h"
#include "Animation/AnimSequenceBoundsShapes.h"
#include "Animation/Skeleton.h"
#include "Delegates/Delegate.h"
#include "Delegates/DelegateCombinations.h"
#include "RendererPrivateUtils.h"
#include "SceneExtensions.h"
#include "SkinningTransformProvider.h"
#include "Skinning/AnimSequenceTransformProviderCommon.h"
#include "SkinningSceneExtensionProxy.h"
#include "UnifiedBuffer.h"
#include "SpanAllocator.h"
#include "RHIGPUReadback.h"

class FRHIGPUBufferReadback;
class UAnimSequence;

namespace UE::AnimSequenceTransformProvider
{
	enum class EBoundsFitStage : uint8
	{
		Idle,
		Pending,
		InFlight,
		Complete
	};

	struct FBoundsFitState
	{
		uint32 Generation = 0;
		EBoundsFitStage Stage = EBoundsFitStage::Idle;
	};

	/** Everything the fit decision depends on, gathered per slot variant so the decision itself is a pure function. */
	struct FBoundsFitInputs
	{
		uint32 Generation = 0;
		uint32 NumFrames = 0;
		EBoundsFitStage Stage = EBoundsFitStage::Idle;
		bool bHasSequence = false;
		bool bAdditive = false;
		bool bAllFramesResident = false;
		bool bShapesResident = false;
		bool bShapesCannotFit = false;
		bool bNeedsMirrorTable = false;
		bool bMirrorTableResident = false;
	};

	enum class EBoundsFitDecision : uint8
	{
		// No fit is pending for this generation.
		None,
		// Frames, shapes or the mirror table are still uploading; ask again next frame.
		Wait,
		Dispatch,
		// The fit can never produce bounds and must be reported as rejected so the game stops waiting.
		Fail
	};

	inline EBoundsFitDecision DecideBoundsFit(const FBoundsFitInputs& Inputs)
	{
		if (Inputs.Generation == 0u || Inputs.Stage != EBoundsFitStage::Pending)
		{
			return EBoundsFitDecision::None;
		}

		// Checked before residency: a sequence without frames, or a shape set with nothing to fit, never becomes resident.
		if (!Inputs.bHasSequence || Inputs.bAdditive || Inputs.NumFrames == 0u || Inputs.bShapesCannotFit)
		{
			return EBoundsFitDecision::Fail;
		}

		if (!Inputs.bAllFramesResident || !Inputs.bShapesResident || (Inputs.bNeedsMirrorTable && !Inputs.bMirrorTableResident))
		{
			return EBoundsFitDecision::Wait;
		}

		return EBoundsFitDecision::Dispatch;
	}

	/** Consecutive readback entries of one fit (one entry per sampled frame), reduced to a single result. */
	struct FBoundsFitRun
	{
		int32 FirstEntry = 0;
		int32 NumEntries = 0;
		FBox Bounds = FBox(ForceInit);
		bool bAccepted = true;
	};

	/**
	 * Groups consecutive entries for which IsSameFit(PreviousIndex, Index) holds and unions their boxes. A fit is accepted
	 * only when every frame produced valid bounds, so a partially evaluated animation never replaces its seed.
	 */
	template <typename FIsSameFit, typename FGetEntryBounds>
	void ReduceBoundsFitEntries(int32 NumEntries, FIsSameFit&& IsSameFit, FGetEntryBounds&& GetEntryBounds, TArray<FBoundsFitRun>& OutRuns)
	{
		OutRuns.Reset();
		for (int32 EntryIndex = 0; EntryIndex < NumEntries; ++EntryIndex)
		{
			if (EntryIndex == 0 || !IsSameFit(EntryIndex - 1, EntryIndex))
			{
				FBoundsFitRun& NewRun = OutRuns.AddDefaulted_GetRef();
				NewRun.FirstEntry = EntryIndex;
			}

			FBoundsFitRun& Run = OutRuns.Last();
			++Run.NumEntries;

			FBox EntryBounds(ForceInit);
			if (GetEntryBounds(EntryIndex, EntryBounds))
			{
				Run.Bounds += EntryBounds;
			}
			else
			{
				Run.bAccepted = false;
			}
		}

		for (FBoundsFitRun& Run : OutRuns)
		{
			Run.bAccepted &= Run.Bounds.IsValid != 0;
		}
	}

	// Index 1 tracks the bounds variant with the opposite mirror state of the sequence entry.
	class FBoundsFitTracker
	{
	public:
		FBoundsFitState* Find(int32 SlotIndex, bool bOppositeMirror)
		{
			TArray<FBoundsFitState>& Variant = States[bOppositeMirror ? 1 : 0];
			return Variant.IsValidIndex(SlotIndex) ? &Variant[SlotIndex] : nullptr;
		}

		bool IsActive(int32 SlotIndex, bool bOppositeMirror) const
		{
			const TArray<FBoundsFitState>& Variant = States[bOppositeMirror ? 1 : 0];
			return Variant.IsValidIndex(SlotIndex)
				&& Variant[SlotIndex].Generation != 0u
				&& Variant[SlotIndex].Stage != EBoundsFitStage::Complete;
		}

		// Marks the fit in flight; the caller owns completing or requeueing it.
		bool StartPass(int32 SlotIndex, bool bOppositeMirror, uint32 Generation)
		{
			FBoundsFitState* State = Find(SlotIndex, bOppositeMirror);
			if (!State || State->Generation != Generation || State->Stage != EBoundsFitStage::Pending)
			{
				return false;
			}

			State->Stage = EBoundsFitStage::InFlight;
			return true;
		}

		// A fit runs once, so completing its pass finishes it whether or not it was accepted. Returns true if it was in flight.
		bool CompletePass(int32 SlotIndex, bool bOppositeMirror, uint32 Generation)
		{
			FBoundsFitState* State = Find(SlotIndex, bOppositeMirror);
			if (!State || State->Generation != Generation || State->Stage != EBoundsFitStage::InFlight)
			{
				return false;
			}

			State->Stage = EBoundsFitStage::Complete;
			check(NumPending > 0u);
			--NumPending;
			return true;
		}

		// Returns an in-flight fit that was never dispatched to Pending so it is requested again.
		void RequeuePass(int32 SlotIndex, bool bOppositeMirror, uint32 Generation)
		{
			FBoundsFitState* State = Find(SlotIndex, bOppositeMirror);
			if (State && State->Generation == Generation && State->Stage == EBoundsFitStage::InFlight)
			{
				State->Stage = EBoundsFitStage::Pending;
			}
		}

		void Reset(int32 SlotIndex, bool bOppositeMirror, uint32 Generation)
		{
			if (SlotIndex < 0)
			{
				return;
			}

			TArray<FBoundsFitState>& Variant = States[bOppositeMirror ? 1 : 0];
			if (Variant.Num() <= SlotIndex)
			{
				Variant.SetNum(SlotIndex + 1);
			}

			FBoundsFitState& State = Variant[SlotIndex];
			if (Generation != 0u && State.Generation == Generation)
			{
				return;
			}

			if (State.Generation != 0u && State.Stage != EBoundsFitStage::Complete)
			{
				check(NumPending > 0u);
				--NumPending;
			}

			State = FBoundsFitState();
			State.Generation = Generation;
			State.Stage = Generation != 0u ? EBoundsFitStage::Pending : EBoundsFitStage::Idle;
			if (Generation != 0u)
			{
				++NumPending;
			}
		}

		uint32 GetNumPending() const
		{
			return NumPending;
		}

	private:
		TArray<FBoundsFitState> States[2];
		uint32 NumPending = 0;
	};

	// Returns null when the opposite mirror state has no tracked record, which selects conservative bounds.
	template <typename TRecord>
	TRecord* SelectMirrorBoundsVariant(TConstArrayView<TRecord*> Records, TConstArrayView<TRecord*> OppositeMirrorRecords, int32 SlotIndex, bool bOppositeMirror)
	{
		if (bOppositeMirror)
		{
			return OppositeMirrorRecords.IsValidIndex(SlotIndex) ? OppositeMirrorRecords[SlotIndex] : nullptr;
		}

		return Records[SlotIndex];
	}
}

class FAnimSequenceTransformProvider
	: public ISceneExtension
	, public IAnimSequenceTransformProvider
{
	DECLARE_SCENE_EXTENSION(RENDERER_API, FAnimSequenceTransformProvider);

	struct FDispatchGroupKey;
	struct FDispatchGroup;
	struct FTrackUpdateRequest;
	struct FBoundsDispatchRequest;
	struct FBoundsShapeRegistryKey;
public:
	FAnimSequenceTransformProvider(FScene& InScene);

	static bool ShouldCreateExtension(FScene& InScene);

	virtual void InitExtension(FScene& InScene) override;

	void RegisterProxy(FAnimSequenceTransformProviderProxy* Proxy) override;
	void UnregisterProxy(FAnimSequenceTransformProviderProxy* Proxy) override;
	void RegisterProxySequence(FAnimSequenceTransformProviderProxy* Proxy, int32 SequenceIndex) override;
	void UnregisterProxySequence(FAnimSequenceTransformProviderProxy* Proxy, int32 SequenceIndex) override;

	struct FBoneTransformWithUniformScale
	{
		float Rotation[4];
		float Translation[3];
		float Scale;

		void SetTransform(const FTransform3f& Xfm)
		{
			SetRotation(Xfm.GetRotation());
			SetTranslation(Xfm.GetTranslation());
			SetScale(Xfm.GetScale3D().X);
		}

		void SetRotation(FQuat4f Q)
		{
			Rotation[0] = Q.X;
			Rotation[1] = Q.Y;
			Rotation[2] = Q.Z;
			Rotation[3] = Q.W;
		}

		void SetTranslation(FVector3f P)
		{
			Translation[0] = P.X;
			Translation[1] = P.Y;
			Translation[2] = P.Z;
		}

		void SetScale(float S)
		{
			Scale = S;
		}
	};

private:
#if UE_ENABLE_DEBUG_DRAWING
	friend class FAnimSequenceTransformProviderDebugView;
#endif

	class FProxyUserData;
	struct FMapping;
	struct FSequence;
	struct FSequenceBounds;
	struct FBoundsShapeSet;

	void ProvideTransforms(FSkinningTransformProvider::FProviderContext& Context);
	void UploadSequences(FRDGScatterUploader& ScatterUploader, uint32 NumTotalFramesRequested);
	void AddBoundsDispatch(
		FRDGBuilder& GraphBuilder,
		const TArray<FBoundsDispatchRequest, SceneRenderingAllocator>& Requests,
		FRDGBuffer* SequenceTransformBuffer,
		FRDGBuffer* RetargetingDataBuffer,
		FRDGBuffer* BoneHierarchyBuffer,
		FRDGBuffer* BoundsBoneBuffer,
		FRDGBuffer* BoundsShapeBuffer,
		FRDGBuffer* BoundsSequenceBuffer,
		TArray<FBoundsDispatchRequest, SceneRenderingAllocator>& OutFailedRequests);
	void PollBoundsReadbacks();
	void EnqueueBoundsReadbacks(FRDGBuilder& GraphBuilder);

#if !UE_BUILD_SHIPPING
	// Development audit: the previous-frame pose each track would re-evaluate must be the pose displayed last frame.
	void ValidatePreviousPoses(const FSkinningTransformProvider::FProviderContext& Context);
#endif
	void TryEnqueueBoundsRequest(
		FProxyUserData& ProxyUserData,
		int32 SequenceIndex,
		uint32 LODIndex,
		TArray<FBoundsDispatchRequest, SceneRenderingAllocator>& OutRequests,
		TArray<FBoundsDispatchRequest, SceneRenderingAllocator>& OutFailedRequests,
		bool bOppositeMirror);
	/** Completes each run's fit and sends one result per run to the owning instance, rejected runs included. */
	static void CompleteBoundsFits(TConstArrayView<FBoundsDispatchRequest> Requests, TConstArrayView<UE::AnimSequenceTransformProvider::FBoundsFitRun> Runs);
	static void CompleteFailedBoundsFits(TConstArrayView<FBoundsDispatchRequest> FailedRequests);
	void AllocateBoundsShapeSpans(FBoundsShapeSet& ShapeSet);
	void ReleaseBoundsShapeSpans(FBoundsShapeSet& ShapeSet, const FBoundsShapeRegistryKey& RegistryKey);

	static void UploadBlockHeaders(
		FRHICommandList& RHICmdList,
		TConstArrayView<FSkinningTransformProvider::FProviderIndirection> Indirections,
		TConstArrayView<FSkinningSceneExtensionProxy*> Proxies,
		uint32& NumTotalFramesRequested,
		uint32& NumTotalSequenceTransforms,
		TConstArrayView<FTrackUpdateRequest> TrackUpdateRequests,
		FRDGBuffer* LayerHeaderBuffer,
		FRDGBuffer* SamplePoseBuffer,
		FRDGBuffer* BoundsHeaderDataBuffer,
		FRDGBuffer* BoundsSequenceReferenceBuffer,
		uint32 NumTotalEntries,
		uint32 NumTotalSamples,
		uint32 NumPerSequenceBounds,
		uint32 NumPerPoseBounds,
		TMap<FDispatchGroupKey, FDispatchGroup>& DispatchGroups);

	// Must mirror the BonesPerGroup shader permutation set.
	static constexpr uint32 MinGroupSize = 64;
	static constexpr uint32 MaxGroupSize = ASTP_MAX_BONES_PER_GROUP;

	static uint32 GetGroupSize(uint32 NumCompactBones)
	{
		return FMath::Clamp(FMath::RoundUpToPowerOfTwo(NumCompactBones), MinGroupSize, MaxGroupSize);
	}

	static uint32 GetGroupSizeIndex(uint32 NumCompactBones)
	{
		return FMath::FloorLog2(GetGroupSize(NumCompactBones)) - FMath::FloorLog2(MinGroupSize);
	}

	static void ComputeGroupParams(
		uint32 NumCompactBones,
		uint32& OutGroupSize,
		uint32& OutInstancesPerGroup,
		uint32& OutSlotsPerInstance)
	{
		OutSlotsPerInstance = FMath::RoundUpToPowerOfTwo(NumCompactBones);
		OutGroupSize = GetGroupSize(NumCompactBones);
		OutInstancesPerGroup = OutGroupSize / OutSlotsPerInstance;
	}

	struct FBoneTables
	{
		TArray<uint16> MeshToCompact;
		TArray<uint16> CompactToMesh;
		TArray<uint16> CompactToParent;
		TArray<uint16> CompactToTargetSkeleton;
		uint32 NumMeshBones = 0;
		uint32 NumCompactBones = 0;
	};

	void BuildBoneTables(
		FBoneTables& BoneTables,
		const USkinnedAsset* SkinnedMesh,
		const FSkeletalMeshLODRenderData& LODRenderData,
		TConstArrayView<FBoneIndexType> BoneMap,
		bool bHasSocketsInBoneMap,
		const FAnimSequenceMirrorSnapshot& MirrorSnapshot);

	struct FAnimCompactBoneTable
	{
		TBitArray<> UsedAnimBones;
		TArray<uint16> AnimCompactToAnimBone;
		TArray<uint16> AnimBoneToAnimCompact;
		uint16 NumAnimCompactBones = 0;
		uint16 NumAnimBones = 0;
		bool bDirty = false;
		uint32 RefCount = 0;
		TSet<FMapping*> ReferencingMappings;
		TSet<FSequence*> ReferencingSequences;

		void Init(uint32 InNumAnimBones)
		{
			NumAnimBones = static_cast<uint16>(InNumAnimBones);
			UsedAnimBones.Init(false, InNumAnimBones);
			AnimBoneToAnimCompact.SetNumUninitialized(InNumAnimBones);
			FMemory::Memset(AnimBoneToAnimCompact.GetData(), 0xFF, InNumAnimBones * sizeof(uint16));
		}

		void Rebuild()
		{
			AnimCompactToAnimBone.Reset();
			FMemory::Memset(AnimBoneToAnimCompact.GetData(), 0xFF, AnimBoneToAnimCompact.Num() * sizeof(uint16));

			for (TConstSetBitIterator<> It(UsedAnimBones); It; ++It)
			{
				const uint16 AnimBone = static_cast<uint16>(It.GetIndex());
				AnimBoneToAnimCompact[AnimBone] = static_cast<uint16>(AnimCompactToAnimBone.Num());
				AnimCompactToAnimBone.Add(AnimBone);
			}

			NumAnimCompactBones = static_cast<uint16>(AnimCompactToAnimBone.Num());
		}
	};

	struct FRetargetingTables
	{
		TArray<EBoneTranslationRetargetingMode::Type> Mode;
		TArray<FTransform3f> Transform;
		TArray<TTuple<FQuat4f, FQuat4f>> RefPoseRetargetQuats;
		TArray<uint16> CompactToAnim;
		TArray<uint16> AnimToCompact;
		bool bRequiresRefPoseRetarget = false;

		const FAnimCompactBoneTable* AnimCompactBoneTable = nullptr;
	};

	void BuildRetargetingTables(
		FRetargetingTables& RetargetingTables,
		USkeleton* AnimSkeleton,
		TConstArrayView<FTransform> AnimRefPose,
		const USkinnedAsset* MeshAsset,
		const FBoneTables& BoneTables,
		FAnimCompactBoneTable& AnimCompactBoneTable,
		EAnimSequenceRootMotionMode RootMotionMode);

	static bool AccumulateAnimCompactBones(const FRetargetingTables& RetargetingTables, uint32 NumCompactBones, FAnimCompactBoneTable& AnimCompactBoneTable);

	FBoundsShapeSet BuildBoundsShapeSet(const FMapping& Mapping, const FBoneTables& BoneTables) const;
	FSequenceBounds* AcquirePerSequenceBounds(FSequence& Sequence, FBoundsShapeSet& ShapeSet, const FAnimSequenceTransformProviderRenderSequence& ProviderSequence, bool bOppositeMirror, bool bPoseMirrored);
	void ReleasePerSequenceBounds(FSequenceBounds& SequenceBounds);

	struct FBoundsSpan
	{
		uint32 BaseOffset = 0;
		uint32 Count = 0;
	};

	struct FBufferAllocation
	{
		bool IsValid() const
		{
			return Count != 0;
		}

		uint32 Offset = 0;
		uint32 Count  = 0;
	};

	using FSequenceRegistryKey = const UAnimSequence*;

	struct FBoundsShapeRegistryKey
	{
		FBoundsShapeRegistryKey() = default;

		FBoundsShapeRegistryKey(const USkinnedAsset* InSkinnedAsset, uint32 InLODIndex, bool bInHasSocketsInBoneMap, uint64 InMirrorSnapshotKey)
			: SkinnedAsset(InSkinnedAsset)
			, LODIndex(InLODIndex)
			, bHasSocketsInBoneMap(bInHasSocketsInBoneMap)
			, MirrorSnapshotKey(InMirrorSnapshotKey)
		{}

		const USkinnedAsset* SkinnedAsset = nullptr;
		uint32 LODIndex = 0;
		bool bHasSocketsInBoneMap = false;
		uint64 MirrorSnapshotKey = 0;

		bool operator==(const FBoundsShapeRegistryKey& Other) const
		{
			return SkinnedAsset == Other.SkinnedAsset && LODIndex == Other.LODIndex && bHasSocketsInBoneMap == Other.bHasSocketsInBoneMap && MirrorSnapshotKey == Other.MirrorSnapshotKey;
		}

		friend uint32 GetTypeHash(const FBoundsShapeRegistryKey& Key)
		{
			return HashCombine(PointerHash(Key.SkinnedAsset), HashCombine(HashCombine(Key.LODIndex, uint32(Key.bHasSocketsInBoneMap)), GetTypeHash(Key.MirrorSnapshotKey)));
		}
	};

	struct FBoundsShapeSet
	{
		FBufferAllocation BufferAllocation;
		FBufferAllocation DenseBoneBufferAllocation;
		FBufferAllocation RangeBufferAllocation;
		TArray<UE::HLSL::FBoundsShapeData> UploadData;
		TArray<UE::HLSL::FBoundsShapeRange> ShapeRanges;
		TArray<uint32> DenseBoneData;
		uint32 RefCount = 0;
		uint16 NumShapes = 0;
		uint16 NumDenseBones = 0;
		bool bCanFitBounds = false;

		bool IsResident() const
		{
			return bCanFitBounds
				&& BufferAllocation.IsValid()
				&& DenseBoneBufferAllocation.IsValid()
				&& (ShapeRanges.IsEmpty() || RangeBufferAllocation.IsValid());
		}
	};

	struct FMappingRegistryKey
	{
		FMappingRegistryKey() = default;

		FMappingRegistryKey(const USkeleton* InSourceSkeleton, const USkinnedAsset* InSkinnedAsset, uint32 InLODIndex, EAnimSequenceRootMotionMode InRootMotionMode, bool bInHasSocketsInBoneMap = false, FName InRetargetSourceName = NAME_None, uint64 InMirrorSnapshotKey = 0)
			: SourceSkeleton(InSourceSkeleton)
			, SkinnedAsset(InSkinnedAsset)
			, LODIndex(InLODIndex)
			, RetargetSourceName(InRetargetSourceName)
			, RootMotionMode(InRootMotionMode)
			, bHasSocketsInBoneMap(bInHasSocketsInBoneMap)
			, MirrorSnapshotKey(InMirrorSnapshotKey)
		{}

		const USkeleton* SourceSkeleton = nullptr;
		const USkinnedAsset* SkinnedAsset = nullptr;
		uint32 LODIndex = 0;
		FName RetargetSourceName = NAME_None;
		EAnimSequenceRootMotionMode RootMotionMode = EAnimSequenceRootMotionMode::RefPose;
		bool bHasSocketsInBoneMap = false;
		uint64 MirrorSnapshotKey = 0;

		bool operator==(const FMappingRegistryKey& Other) const
		{
			return SourceSkeleton == Other.SourceSkeleton && SkinnedAsset == Other.SkinnedAsset && LODIndex == Other.LODIndex && RootMotionMode == Other.RootMotionMode && bHasSocketsInBoneMap == Other.bHasSocketsInBoneMap && RetargetSourceName == Other.RetargetSourceName && MirrorSnapshotKey == Other.MirrorSnapshotKey;
		}

		friend uint32 GetTypeHash(const FMappingRegistryKey& Key)
		{
			return HashCombine(
				PointerHash(Key.SourceSkeleton, PointerHash(Key.SkinnedAsset)),
				HashCombine(
					HashCombine(Key.LODIndex, uint32(Key.RootMotionMode)),
					HashCombine(uint32(Key.bHasSocketsInBoneMap), HashCombine(GetTypeHash(Key.RetargetSourceName), GetTypeHash(Key.MirrorSnapshotKey)))));
		}
	};

	struct FSequence
	{
		FSequenceRegistryKey RegistryKey;
		FBufferAllocation BufferAllocation;
		const UAnimSequence* Sequence = nullptr;
		FAnimCompactBoneTable* AnimCompactBoneTable = nullptr;
		const USkeleton* Skeleton = nullptr;
		FFrameRate SampleRate;
		TBitArray<> FramesRequested;
		TBitArray<> FramesUploaded;
		uint32 NumFramesRequested = 0;
		uint32 NumFramesUploaded = 0;
		float PlayLength = 0.0f;
		uint32 RefCount = 0;
		uint32 NumFrames = 0;
		uint32 NumAnimBones = 0;
		uint32 NumSampleRateLevels = 0;
		uint32 CurrentSampleRateLevel = 0;
		uint32 TargetSampleRateLevel = 0;
		uint32 NextFrameToUpload = 0;
		bool bBoundsPending = false;
		bool bBoundsUploadDemand = false;
		bool bPlaybackDemand = false;

		uint32 GetFloat4sPerBone() const;

		uint64 GetAllocatedSize() const
		{
			return FramesRequested.GetAllocatedSize() + FramesUploaded.GetAllocatedSize();
		}

		void InitUploadState()
		{
			FramesUploaded.Init(false, NumFrames);
			FramesRequested.Init(false, NumFrames);
			NumFramesUploaded = 0;
			NumFramesRequested = 0;
			CurrentSampleRateLevel = NumSampleRateLevels;
			TargetSampleRateLevel = (NumSampleRateLevels > 0) ? NumSampleRateLevels - 1 : 0;
			NextFrameToUpload = 0;
			bPlaybackDemand = false;
			bBoundsPending = false;
			bBoundsUploadDemand = false;
		}

		uint32 GetNumAnimCompactBones() const
		{
			return AnimCompactBoneTable ? AnimCompactBoneTable->NumAnimCompactBones : NumAnimBones;
		}

		uint32 GetNumFramesAtStep(uint32 Step) const
		{
			return NumFrames > 0 ? (NumFrames + Step - 1) / Step : 0;
		}

		uint32 GetLastFrameAtStep(uint32 Step) const
		{
			return NumFrames > 0 ? ((NumFrames - 1) / Step) * Step : 0;
		}

		uint32 GetFirstMipUploadTransforms() const
		{
			if (CurrentSampleRateLevel != NumSampleRateLevels)
			{
				return 0;
			}

			return GetNumFramesAtStep(GetSampleStep()) * GetNumAnimCompactBones();
		}

		int32 RequestFrame(int32 Index, uint32& OutTotalFramesRequested, uint32& OutTotalSequenceTransforms)
		{
			bPlaybackDemand = true;

			if (!FramesUploaded[Index] && CurrentSampleRateLevel == NumSampleRateLevels)
			{
				auto Bit = FramesRequested[Index];
				if (!Bit)
				{
					Bit = true;
					NumFramesRequested++;
					OutTotalFramesRequested++;
					OutTotalSequenceTransforms += GetNumAnimCompactBones();
					return 1;
				}
			}
			return 0;
		}

		bool AreFramesUploadedAtStep(uint32 Step) const
		{
			if (NumFrames == 0)
			{
				return false;
			}

			const uint32 SafeStep = FMath::Max(1u, Step);
			const uint32 LastFrame = GetLastFrameAtStep(SafeStep);
			for (uint32 FrameIndex = 0; FrameIndex <= LastFrame; FrameIndex += SafeStep)
			{
				if (!FramesUploaded.IsValidIndex(static_cast<int32>(FrameIndex)) || !FramesUploaded[FrameIndex])
				{
					return false;
				}
			}
			return true;
		}

		uint32 GetSampleStep() const;

		void GetKeyIndicesFromTime(int32& OutKey0, int32& OutKey1, float& OutAlpha, float Time, EAnimSequenceTrackLoopMode LoopMode) const;
	};

	struct FSequenceBoundsKey
	{
		FSequence* Sequence = nullptr;
		FBoundsShapeSet* ShapeSet = nullptr;
		EAnimSequenceRootMotionMode RootMotionMode = EAnimSequenceRootMotionMode::RefPose;
		uint32 BoundsRevision = 0;

		// Whether the fitted pose is actually mirrored, so a mirror request without mirror data shares the unmirrored record.
		bool bPoseMirrored = false;

		bool operator==(const FSequenceBoundsKey& Other) const
		{
			return Sequence == Other.Sequence && ShapeSet == Other.ShapeSet && RootMotionMode == Other.RootMotionMode && BoundsRevision == Other.BoundsRevision && bPoseMirrored == Other.bPoseMirrored;
		}

		friend uint32 GetTypeHash(const FSequenceBoundsKey& Key)
		{
			return PointerHash(Key.Sequence, PointerHash(Key.ShapeSet, HashCombine(HashCombine(uint32(Key.RootMotionMode), Key.BoundsRevision), uint32(Key.bPoseMirrored))));
		}
	};

	struct FSequenceBounds
	{
		FSequenceBoundsKey RegistryKey;
		FBufferAllocation Allocation;
		FBoxSphereBounds Seed = FBoxSphereBounds(ForceInit);
		uint32 RefCount = 0;
		bool bSeedExact = false;
	};

	struct FMapping
	{
		FBufferAllocation MappingTransformBufferAllocation;
		FBufferAllocation RetargetingDataBufferAllocation;
		TArray<FTransform3f> InvGlobalRefPoseTransforms;
		uint32 RetargetingTransformBufferOffset = 0;
		uint32 InvGlobalRefPoseTransformBufferOffset = 0;
		FRetargetingTables RetargetingTables;
		const USkeleton* SourceSkeleton = nullptr;
		const USkinnedAsset* SkinnedAsset = nullptr;
		FName RetargetSourceName = NAME_None;
		EAnimSequenceRootMotionMode RootMotionMode = EAnimSequenceRootMotionMode::RefPose;
		uint32 LODIndex = 0;
		uint32 NumMeshBones = 0;
		uint32 NumCompactBones = 0;
		uint32 RefCount = 0;
		uint64 MirrorSnapshotKey = 0;
		bool bHasSocketsInBoneMap = false;

		uint64 GetAllocatedSize() const
		{
			return InvGlobalRefPoseTransforms.GetAllocatedSize()
				+ RetargetingTables.Mode.GetAllocatedSize()
				+ RetargetingTables.Transform.GetAllocatedSize()
				+ RetargetingTables.RefPoseRetargetQuats.GetAllocatedSize()
				+ RetargetingTables.CompactToAnim.GetAllocatedSize()
				+ RetargetingTables.AnimToCompact.GetAllocatedSize();
		}
	};

	using EBoundsFitStage = UE::AnimSequenceTransformProvider::EBoundsFitStage;
	using FBoundsFitState = UE::AnimSequenceTransformProvider::FBoundsFitState;

	struct FBoundsDispatchRequest
	{
		TWeakObjectPtr<UAnimSequenceTransformProviderDataInstance> Instance;
		FProxyUserData* ProxyUserData = nullptr;
		const FSequence* Sequence = nullptr;
		const FSequenceBounds* SequenceBounds = nullptr;
		const FMapping* Mapping = nullptr;
		const FBoundsShapeSet* BoundsShapeSet = nullptr;
		uint32 SlotIndex = 0;
		uint32 Generation = 0;
		bool bMirrored = false;
		bool bOppositeMirror = false;
		// Whether the dispatch actually mirrors: a mirror request plays unmirrored when the bounds LOD has no mirror data.
		bool bPoseMirrored = false;
	};

	struct FTrackData
	{
		const FMapping& Mapping;
		FSequence& Sequence;
		uint16 SequenceIndex;
		float Position;
		EAnimSequenceTrackLoopMode LoopMode;
		uint32 NumAnimCompactBones;
	};

	class FProxyUserData : public FInstancedSkinningSceneExtensionProxyUserData
	{
	public:
		static constexpr uint32 InvalidBoneMaskOffset = ASTP_INVALID_BONE_MASK_OFFSET;

		FProxyUserData(FAnimSequenceTransformProviderProxy* Proxy);

		static constexpr uint32 MaxDynamicBoundsCompactBones = ASTP_MAX_DYNAMIC_BOUNDS_COMPACT_BONES;

		void CompleteBoundsFitPass(int32 SequenceIndex, uint32 Generation, bool bOppositeMirror)
		{
			// A finished fit asks for no further frames, so it no longer holds upload demand.
			if (BoundsFits.CompletePass(SequenceIndex, bOppositeMirror, Generation)
				&& !BoundsFits.IsActive(SequenceIndex, !bOppositeMirror))
			{
				if (FSequence* Sequence = Sequences[SequenceIndex])
				{
					Sequence->bBoundsUploadDemand = false;
				}
			}
		}

		void ResetBoundsFit(int32 SequenceIndex, uint32 Generation, bool bOppositeMirror = false)
		{
			BoundsFits.Reset(SequenceIndex, bOppositeMirror, Generation);
		}

		// Grows every per-slot table to at least NumSlots. LODs must be sized first.
		void GrowSlots(int32 NumSlots)
		{
			if (Sequences.Num() >= NumSlots)
			{
				return;
			}

			Sequences.SetNumZeroed(NumSlots);
			SequenceMirrored.SetNum(NumSlots, false);
			SequenceBounds.SetNumZeroed(NumSlots);
			if (bPoseMirroringEnabled)
			{
				OppositeMirrorSequenceBounds.SetNumZeroed(NumSlots);
			}

			SequenceToMappingTable.SetNumZeroed(NumSlots * LODs.Num());
		}

		FAnimSequenceTransformProviderRenderData* GetRenderData() const
		{
			return RenderData;
		}

		FSequence* TryGetSequence(uint16 InSequenceIndex) const
		{
			return Sequences.IsValidIndex(InSequenceIndex) ? Sequences[InSequenceIndex] : nullptr;
		}

		FSequence& GetSequence(uint16 InSequenceIndex) const
		{
			check(Sequences.IsValidIndex(InSequenceIndex) && Sequences[InSequenceIndex]);
			return *Sequences[InSequenceIndex];
		}

		const FMapping& GetMapping(uint16 InSequenceIndex, uint32 LODIndex) const
		{
			check(LODIndex >= MinLODLevel && LODIndex < (uint32)LODs.Num());
			check(Sequences.IsValidIndex(InSequenceIndex) && Sequences[InSequenceIndex]);
			FMapping* Mapping = SequenceToMappingTable[InSequenceIndex * LODs.Num() + LODIndex];
			check(Mapping);
			return *Mapping;
		}

		FTrackData GetTrackDataForSequence(uint16 InSequenceIndex, double Position, uint32 LODIndex, EAnimSequenceTrackLoopMode LoopMode) const
		{
			FSequence& Sequence = GetSequence(InSequenceIndex);
			const float WrappedPosition = FAnimSequenceTrackPackedData::WrapPosition(LoopMode, Position, Sequence.PlayLength);

			return FTrackData
			{
				  .Mapping  = GetMapping(InSequenceIndex, LODIndex)
				, .Sequence = Sequence
				, .SequenceIndex = InSequenceIndex
				, .Position = WrappedPosition
				, .LoopMode = LoopMode
				, .NumAnimCompactBones = Sequence.GetNumAnimCompactBones()
			};
		}

		struct FLOD
		{
			FBoneTables BoneTables;
			FBufferAllocation BoneMapBufferAllocation;
			FBoundsShapeSet* BoundsShapeSet = nullptr;
			TArray<uint16> CompactToMirrorCompact;
			TArray<FQuat4f> ComponentSpaceRefRotations;
			int32 BoneMapBufferOffset = 0;
			EAxis::Type MirrorAxis = EAxis::None;
			bool bHasValidMirrorData = false;
			bool bUploaded = false;

			/** Whether a mirror request is honored on this LOD; without mirror data the pose plays unmirrored. */
			bool ShouldMirror(bool bRequestMirror) const
			{
				return bRequestMirror && bHasValidMirrorData;
			}

			uint32 GetMirrorAxisFor(bool bRequestMirror = true) const
			{
				return ShouldMirror(bRequestMirror) ? uint32(MirrorAxis) : uint32(EAxis::None);
			}

			uint32 GroupSize         = 0;
			uint32 InstancesPerGroup = 1;
			uint32 SlotsPerInstance  = 0;
			FDispatchGroup* DispatchGroup = nullptr;

			TArray<uint32> BoneMaskBufferOffsets;

			bool IsValid() const
			{
				return BoneTables.NumCompactBones != 0;
			}
		};

		bool ShouldBuildPerPoseBounds() const
		{
			return BoundsQuality == EAnimSequenceBoundsQuality::PerPose;
		}

		bool ShouldBuildDynamicBounds() const
		{
			return BoundsQuality != EAnimSequenceBoundsQuality::Conservative;
		}

		bool ShouldEvaluatePerPoseBounds(const FLOD& LOD) const;

		FAnimSequenceTransformProviderRenderData* RenderData = nullptr;
		TWeakObjectPtr<UAnimSequenceTransformProviderDataInstance> BoundsOwner;
		const FInstancedSkinningSceneExtensionProxy& SceneExtensionProxy;
		TArray<const UBlendProfile*> BlendProfiles;
		TArray<FSequence*> Sequences;
		TBitArray<> SequenceMirrored;
		TArray<FSequenceBounds*> SequenceBounds;
		TArray<FSequenceBounds*> OppositeMirrorSequenceBounds;
		UE::AnimSequenceTransformProvider::FBoundsFitTracker BoundsFits;
		TArray<FMapping*> Mappings;
		TArray<FMapping*> SequenceToMappingTable;
		TArray<FLOD> LODs;
		uint32 MinLODLevel = 0;
		uint32 NumMeshBones = 0;
		bool bIsNaniteMesh = false;
		bool bPoseMirroringEnabled = false;
		EAnimSequenceBoundsQuality BoundsQuality = EAnimSequenceBoundsQuality::Conservative;
		EAnimSequenceRootMotionMode RootMotionMode = EAnimSequenceRootMotionMode::RefPose;
		uint32 BoundsRevision = 0;
		uint64 MirrorSnapshotKey = 0;
		FBoundsSpan PerSequenceBounds;
		FBoundsSpan PerPoseBounds;

		uint64 GetAllocatedSize() const
		{
			uint64 Size = Sequences.GetAllocatedSize() + SequenceMirrored.GetAllocatedSize() + SequenceBounds.GetAllocatedSize() + OppositeMirrorSequenceBounds.GetAllocatedSize() + Mappings.GetAllocatedSize()
				+ SequenceToMappingTable.GetAllocatedSize() + BlendProfiles.GetAllocatedSize();
			for (const FLOD& LOD : LODs)
			{
				Size += LOD.BoneTables.MeshToCompact.GetAllocatedSize()
					+ LOD.BoneTables.CompactToMesh.GetAllocatedSize()
					+ LOD.BoneTables.CompactToParent.GetAllocatedSize()
					+ LOD.BoneTables.CompactToTargetSkeleton.GetAllocatedSize()
					+ LOD.CompactToMirrorCompact.GetAllocatedSize()
					+ LOD.ComponentSpaceRefRotations.GetAllocatedSize()
					+ LOD.BoneMaskBufferOffsets.GetAllocatedSize();
			}
			return Size;
		}
	};

	void BuildLODMirrorTables(
		FProxyUserData::FLOD& LOD,
		const USkinnedAsset* SkinnedAsset,
		const FAnimSequenceMirrorSnapshot& MirrorSnapshot,
		TConstArrayView<FTransform> ComponentRefPose) const;

	static void WriteMirrorTableData(
		TArrayView<UE::HLSL::FBoneHierarchyData> Buffer,
		const FProxyUserData::FLOD& LOD);

	struct FProxyRegistrationContext
	{
		FProxyUserData* ProxyUserData = nullptr;
		FInstancedSkinningSceneExtensionProxy* ExtensionProxy = nullptr;
		const USkinnedAsset* SkinnedAsset = nullptr;
		TConstArrayView<FMatrix44f> InvGlobalRefPoseTransforms;
		int32 MinLODIndex = 0;
		int32 NumLODs = 0;
	};

	static uint32 GetBoundsLODIndex(const FProxyUserData& ProxyUserData);

	void RegisterProxySequenceInternal(
		const FProxyRegistrationContext& Context,
		int32 SequenceIndex,
		const FAnimSequenceTransformProviderRenderSequence& ProviderSequence);

	void UnregisterProxySequenceInternal(FProxyUserData& ProxyUserData, int32 SequenceIndex, int32 NumLODs);

	/**
	 * Clears pointers that in-flight bounds readbacks hold into registry objects about to be released. INDEX_NONE detaches
	 * every sequence and the proxy itself; a sequence index keeps the proxy so its stale fit pass still completes.
	 */
	void DetachBoundsReadbacks(const FProxyUserData& ProxyUserData, int32 SequenceIndex);

	TMap<FMappingRegistryKey, TUniquePtr<FMapping>> MappingRegistry;
	TMap<FBoundsShapeRegistryKey, TUniquePtr<FBoundsShapeSet>> BoundsShapeRegistry;
	TMap<FSequenceBoundsKey, TUniquePtr<FSequenceBounds>> SequenceBoundsRegistry;
	TMap<FSequenceRegistryKey, TUniquePtr<FSequence>> SequenceRegistry;
	TMap<const USkeleton*, TUniquePtr<FAnimCompactBoneTable>> AnimCompactBoneTableRegistry;

#if !UE_BUILD_SHIPPING
	struct FPoseAuditSample
	{
		int32 SequenceIndex = INDEX_NONE;
		float Weight = 0.0f;
		float TimePosition = 0.0f;
		float Length = 0.0f;
		bool bLoop = false;
	};

	struct FPoseAuditPose
	{
		TArray<FPoseAuditSample, TInlineAllocator<6>> Samples;
		float LayerWeight = 0.0f;
		bool bPoseMirrored = false;
		bool bBlending = false;
	};

	struct FPoseAudit
	{
		TMap<uint64, FPoseAuditPose> DisplayedPoses;
		double EvaluationTime = 0.0;
		uint64 FrameNumber = MAX_uint64;
	};

	TMap<const FAnimSequenceTransformProviderRenderData*, FPoseAudit> PoseAudits;
	uint64 NumPoseAuditComparisons = 0;
	uint64 NumPoseAuditMismatches = 0;
	uint64 NumPoseAuditInterrupts = 0;
	uint64 LastPoseAuditLogFrame = MAX_uint64;
#endif

	TSet<FSequence*> SequencesToUpload;
	TSet<FMapping*> MappingsToUpload;
	TSet<FAnimCompactBoneTable*> AnimCompactBoneTablesToUpload;
	TSet<FProxyUserData*> ProxyUserDatasToUpload;
	TSet<FBoundsShapeSet*> BoundsShapeSetsToUpload;
	TSet<FSequenceBounds*> BoundsSequencesToUpload;

	struct FBoundsReadback
	{
		TUniquePtr<FRHIGPUBufferReadback> Buffer;
		TRefCountPtr<FRDGPooledBuffer> ResultBuffer;
		TArray<FBoundsDispatchRequest, SceneRenderingAllocator> Requests;
		uint32 NumResults = 0;
		bool bCopyEnqueued = false;
	};
	TArray<FBoundsReadback> BoundsReadbacks;

	FSkinningSpanAllocator SequenceTransformAllocator;
	FSkinningSpanAllocator BoundsSequenceAllocator;
	FSkinningSpanAllocator BoundsShapeAllocator;
	FSkinningSpanAllocator BoundsShapeRangeAllocator;
	FSkinningSpanAllocator BoundsBoneAllocator;
	FRDGAsyncScatterUploadBuffer SequenceTransformUploadBuffer;
	FRDGAsyncScatterUploadBuffer BoundsShapeUploadBuffer;
	FRDGAsyncScatterUploadBuffer BoundsShapeRangeUploadBuffer;
	FRDGAsyncScatterUploadBuffer BoundsBoneUploadBuffer;
	FRDGAsyncScatterUploadBuffer BoundsSequenceUploadBuffer;
	TPersistentStructuredBuffer<FVector4f> SequenceTransformPersistentBuffer;
	TPersistentStructuredBuffer<UE::HLSL::FBoundsShapeData> BoundsShapePersistentBuffer;
	TPersistentByteAddressBuffer<uint32> BoundsBonePersistentBuffer;
	TPersistentByteAddressBuffer<UE::HLSL::FBoundsShapeRange> BoundsShapeRangePersistentBuffer;
	TPersistentStructuredBuffer<UE::HLSL::FBoundsHeaderData> BoundsHeaderDataPersistentBuffer;
	TPersistentStructuredBuffer<UE::HLSL::FBoundsTrackResult> BoundsTrackResultPersistentBuffer;
	TPersistentStructuredBuffer<UE::HLSL::FBoundsSequenceData> BoundsSequencePersistentBuffer;
	TPersistentStructuredBuffer<UE::HLSL::FBoundsSequenceReference> BoundsSequenceReferencePersistentBuffer;

	FSpanAllocator RetargetingDataAllocator;
	FRDGAsyncScatterUploadBuffer RetargetingDataUploadBuffer;
	TPersistentByteAddressBuffer<UE::HLSL::FBoneRetargetingData> RetargetingDataPersistentBuffer;

	FSpanAllocator BoneHierarchyAllocator;
	FRDGAsyncScatterUploadBuffer BoneHierarchyUploadBuffer;
	TPersistentByteAddressBuffer<UE::HLSL::FBoneHierarchyData> BoneHierarchyPersistentBuffer;

	FSpanAllocator BoneMaskAllocator;
	TPersistentByteAddressBuffer<float> BoneMaskPersistentBuffer;
	FRDGAsyncScatterUploadBuffer BoneMaskUploadBuffer;

	uint64 TotalProxyMemory = 0;
	uint64 TotalMappingMemory = 0;
	uint64 TotalSequenceMemory = 0;
	TArray<UE::HLSL::FBoundsSequenceData> BoundsSequenceSeeds;
	bool bBoundsSequenceSeedsDirty = false;
	bool bHalfPrecisionSequences = false;

	uint32 GetFloat4sPerBone() const
	{
		return bHalfPrecisionSequences ? 1 : 2;
	}

	void WriteBoneTransform(TArrayView<FVector4f>& DstFloat4s, uint32 Index, const FBoneTransformWithUniformScale& Transform) const;
};