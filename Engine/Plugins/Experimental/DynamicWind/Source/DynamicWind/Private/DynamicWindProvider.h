// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/AssetUserData.h"
#include "Engine/SkeletalMesh.h"
#include "EngineDefines.h"
#include "SkeletalMeshTypes.h"
#include "HLSLTypeAliases.h"
#include "Shared/DynamicWindCommon.h"
#include "DynamicWindParameters.h"
#include "Skinning/SkinningTransformProvider.h"
#include "SkinningSceneExtensionProxy.h"
#include "SkinningDefinitions.h"
#include "RenderGraphResources.h"
#include "Animation/TransformProviderData.h"

#include "DynamicWindStats.h"
#include "DynamicWindForceHistory.h"
#include "DynamicWindProviderDebug.h"

class USkeleton;
class FSceneInterface;
class UDynamicWindSkeletalData;
class FTextureRenderTargetResource;

// int32 counterparts of the shared shader defines, named because they are used widely as loop bounds, array
// sizes and allocator arguments. The block dimensions get no alias: they appear in one expression.
constexpr int32 DynamicWindMaxExternalVolumes = DYNAMIC_WIND_MAX_EXTERNAL_VOLUMES;
constexpr int32 DynamicWindOccupancyMaxLevels = DYNAMIC_WIND_OCCUPANCY_MAX_LEVELS;
constexpr int32 DynamicWindMaxExternalLevelInfo = DYNAMIC_WIND_MAX_EXTERNAL_LEVEL_INFO;

static_assert(
	DYNAMIC_WIND_OCCUPANCY_BLOCK_X * DYNAMIC_WIND_OCCUPANCY_BLOCK_Y * DYNAMIC_WIND_OCCUPANCY_BLOCK_Z == 32,
	"An occupancy block is packed into one uint, so its cell dimensions must multiply to 32.");

/** DynamicWind.CompileDebugShaders: whether cooks include the debug pipeline permutations and debug view shaders. */
bool ShouldCompileDynamicWindDebugShaders();

/**
 * DynamicWind.Mode 0 (parametric): only the stylized cardinal animation runs. It allocates no bone state and
 * no per-instance tracks, and ignores forces.
 */
bool IsDynamicWindParametricMode();

/** External volume as handed to the renderer. Valid only for the render command that carries it. */
struct FDynamicWindExternalVolumeDesc
{
	FTextureRenderTargetResource* Resource = nullptr;
	FMatrix44f VolumeUVToWorld = FMatrix44f::Identity;
	FMatrix44f WorldToVolumeUV = FMatrix44f::Identity;
	float VelocityToMeters = 0.01f;
};

/** Render-thread state for one external volume. Holds a counted reference to the RHI texture. */
struct FDynamicWindExternalVolume
{
	FTextureRHIRef Texture;
	FMatrix44f VolumeUVToWorld = FMatrix44f::Identity;
	FMatrix44f WorldToVolumeUV = FMatrix44f::Identity;
	float VelocityToMeters = 0.01f;
	FIntVector Resolution = FIntVector::ZeroValue;

	/**
	 * Occupancy pyramid layout for this volume, derived from Resolution when the volume is set. Each entry is
	 * one level: xyz = that level's block dimensions, w = its absolute offset into the shared occupancy
	 * buffer. Every volume gets its own mask; they are regions of one buffer so the cull can test them all
	 * through a single binding. Entries past NumOccupancyLevels are degenerate.
	 */
	uint32 NumOccupancyLevels = 0;
	FUintVector4 OccupancyLevelInfo[DynamicWindOccupancyMaxLevels] = {};
};

#define DYNAMIC_WIND_DEBUG_SKELETON_NAMES (UE_BUILD_DEBUG | UE_BUILD_DEVELOPMENT)

class FDynamicWindTransformProvider
{
public:
	explicit FDynamicWindTransformProvider(FScene& InScene);
	FDynamicWindTransformProvider() = delete;
	~FDynamicWindTransformProvider();

	bool Register();
	bool Unregister();

	static FDynamicWindTransformProvider* FindForScene(const FSceneInterface* Scene);

	void RegisterProxy(
		FInstancedSkinningSceneExtensionProxy* ExtensionProxy,
		const UDynamicWindSkeletalData* InSkeletalData,
		TInterval<uint32> ActiveInstances);

	void UnregisterProxy(FInstancedSkinningSceneExtensionProxy* ExtensionProxy);

	void AddComponentId(uint32 AssetUniqueId, FPrimitiveComponentId ComponentId);
	void RemoveComponentId(uint32 AssetUniqueId, FPrimitiveComponentId ComponentId);

	int32 UpdateParameters(const FDynamicWindParameters& Parameters);
	void SetForces(TArray<FDynamicWindForceSourceDesc>&& InForces);
	void EmitTemporalEvent(uint64 SourceId, const FDynamicWindTemporalEventParameters& Event);
	void SetPushCapsules(TArray<FDynamicWindPushCapsule>&& InCapsules);
	void SetExternalVolumes(TArray<FDynamicWindExternalVolumeDesc>&& InVolumes);

	/** Registered external volumes. Render-thread state. */
	const TArray<FDynamicWindExternalVolume>& GetExternalVolumes() const
	{
		return ExternalVolumes;
	}

	float GetBlendedWindAmplitude() const;

	const TArray<FDynamicWindForce>& GetForces() const
	{
		return Forces;
	}

#if UE_ENABLE_DEBUG_DRAWING
	const FDynamicWindProviderDebugState& GetDebugState() const
	{
		return Debug;
	}
#endif

	const TArray<FDynamicWindForceHistorySample>& GetForceHistory() const
	{
		return ForceHistory;
	}

	uint32 GetNumTrackSlots() const
	{
		return uint32(State.SlotPoolAllocator.GetMaxSize());
	}

	TRefCountPtr<FRDGPooledBuffer> GetTrackSlotsPooledBuffer() const
	{
		return State.TrackSlotsBuffer;
	}

	TRefCountPtr<FRDGPooledBuffer> GetBendStatePooledBuffer() const
	{
		return BendStateBuffer;
	}

	TRefCountPtr<FRDGPooledBuffer> GetWorldStatePooledBuffer() const
	{
		return WorldStateBuffer;
	}

	FRDGBufferRef RegisterBoneDataBuffer(FRDGBuilder& GraphBuilder)
	{
		return BoneDataBuffer.Register(GraphBuilder);
	}

#if UE_ENABLE_DEBUG_DRAWING
	FRDGBufferRef RegisterDebugBoneDataBuffer(FRDGBuilder& GraphBuilder)
	{
		return DebugBoneDataBuffer.Register(GraphBuilder);
	}

#endif

	struct FDebugAssetDesc
	{
		uint32 AssetInfoIndex = 0;
		uint32 NumBones = 0;
		uint32 BoneDataOffset = 0;
	};

	void GetDebugAssets(TArray<FDebugAssetDesc>& OutAssets) const;

private:
	using FBoneDataBuffer = TPersistentByteAddressBuffer<FDynamicWindBoneData>;
	using FBoneDataUploader = TByteAddressBufferScatterUploader<FDynamicWindBoneData>;
	using FDirectionalBoneDataBuffer = TPersistentByteAddressBuffer<FDynamicWindBoneDirectionalData>;
	using FDirectionalBoneDataUploader = TByteAddressBufferScatterUploader<FDynamicWindBoneDirectionalData>;
#if UE_ENABLE_DEBUG_DRAWING
	using FDebugBoneDataBuffer = TPersistentByteAddressBuffer<FDynamicWindDebugBoneData>;
	using FDebugBoneDataUploader = TByteAddressBufferScatterUploader<FDynamicWindDebugBoneData>;
#endif
	using FLeafPathBuffer = TPersistentByteAddressBuffer<uint32>;
	using FLeafPathUploader = TByteAddressBufferScatterUploader<uint32>;
	using FForceHistoryBuffer = TPersistentStructuredBuffer<FDynamicWindForceHistorySample>;
	using FForceHistoryUploader = TStructuredBufferScatterUploader<FDynamicWindForceHistorySample>;
	using FTemporalEventBuffer = TPersistentStructuredBuffer<FDynamicWindForceTemporalEventData>;
	using FTemporalEventUploader = TStructuredBufferScatterUploader<FDynamicWindForceTemporalEventData>;

	struct FAssetKey
	{
		uint32 AssetUniqueId = 0;

		bool operator==(const FAssetKey& Other) const
		{
			return AssetUniqueId == Other.AssetUniqueId;
		}

		friend uint32 GetTypeHash(const FAssetKey& Key)
		{
			return Key.AssetUniqueId;
		}
	};

	class FProxyUserData : public FInstancedSkinningSceneExtensionProxyUserData
	{
	public:
		int32 AssetEntryIndex = INDEX_NONE;
	};

	struct FAssetEntry
	{
		uint64 UserDataHash = 0;
		uint32 NumBones = 0;
		uint32 NumLeafBones = 0;
		uint32 PathBufferSlot = 0;
		uint32 PathBufferSize = 0;
		uint32 ReferenceCount = 0;
		uint32 CardinalStateBase = ~uint32(0);
		uint32 CardinalStateCount = 0;
		float AssetSphereRadius = 0.f;
		bool bIsNanite = false;
		bool bCardinalStateFresh = true;
	#if DYNAMIC_WIND_DEBUG_SKELETON_NAMES
		FName SkeletonName;
	#endif

		FDynamicWindSkeletonData Data;
		TArray<FDynamicWindBoneData>      PendingBoneData;
		TArray<FDynamicWindBoneDirectionalData> PendingDirectionalBoneData;
		TArray<uint32>                    PendingLeafPathData;
#if UE_ENABLE_DEBUG_DRAWING
		TArray<FDynamicWindDebugBoneData> PendingDebugBoneData;
#endif
	};

	void ProvideTransforms(FSkinningTransformProvider::FProviderContext& Context);

	FRDGTextureRef RegisterWindTexture(FRDGBuilder& GraphBuilder, FSamplerStateRHIRef& OutSampler) const;

	void FlushPendingUploads(
		FRDGBuilder& GraphBuilder,
		FRDGBufferRef& OutBoneDataBufferRDG,
		FRDGBufferRef& OutDirectionalBoneDataBufferRDG,
		FRDGBufferRef& OutLeafPathBufferRDG);

	static void BuildLeafBonePathData(
		const FReferenceSkeleton& RefSkeleton,
		const FSkeletalMeshUnifiedBoneIndices* UnifiedIndices,
		TArray<uint32>& OutPackedData,
		uint32& OutNumLeafBones);

	void WriteBoneDataForSkeleton(
		FAssetEntry& AssetEntry,
		const UDynamicWindSkeletalData* Data,
		const FReferenceSkeleton& RefSkeleton,
		uint32 NumBonesInSkeleton);

	void BuildSkeletonDataAndIndex(
		TArrayView<UE::HLSL::FDynamicWindSkeletonData> OutSkeletonData,
		TMap<uint32, int32>& OutAssetIdToHeaderIndex) const;

private:
	FScene& Scene;

	TMap<FAssetKey, FAssetEntry> AssetLookup;
	TSet<FAssetKey> DirtyAssets;

	const FAssetEntry* FindAssetEntry(uint32 AssetUniqueId) const
	{
		return AssetLookup.Find(FAssetKey{ AssetUniqueId });
	}

	// BoneDataAllocator's offsets index both buffers.
	FSpanAllocator BoneDataAllocator;
	FBoneDataBuffer BoneDataBuffer;
	FDirectionalBoneDataBuffer DirectionalBoneDataBuffer;

#if UE_ENABLE_DEBUG_DRAWING
	FDebugBoneDataBuffer DebugBoneDataBuffer;
#endif

	FSpanAllocator LeafPathAllocator;
	FLeafPathBuffer LeafPathBuffer;

	TRefCountPtr<FRDGPooledBuffer> BendStateBuffer;
	TRefCountPtr<FRDGPooledBuffer> WorldStateBuffer;
	FSpanAllocator BoneStateAllocator;

	struct FState
	{
		TRefCountPtr<FRDGPooledBuffer> TrackSlotsBuffer;
		TRefCountPtr<FRDGPooledBuffer> HashTableBuffer;
		TRefCountPtr<FRDGPooledBuffer> SlotBitmapBuffer;

		FSpanAllocator SlotPoolAllocator;
		FSpanAllocator SlotBitmapAllocator;
		FSpanAllocator HashSpaceAllocator;

		struct FBoneStateChunk
		{
			uint32 StartSlot;
			uint32 BoneStateOffset;
			uint32 NumElements;
		};

		struct FAssetStateEntry
		{
			FDynamicWindAssetInfo Info;
			FAssetKey AssetKey;
			TArray<FBoneStateChunk> BoneStateChunks;
			uint32 RefCount = 0;
			uint32 DemandUnmet = 0;
			uint32 HighWater = INDEX_NONE;
			uint32 MinCommittedSlots = 0;
			uint32 Generation = 0;
			float  TimeBelowTrim = 0.f;
			FSkinningAssetBatchKey BatchKey;
#if UE_ENABLE_DEBUG_DRAWING
			FDynamicWindAssetDebugState Debug;
#endif
		};

		TSparseArray<FAssetStateEntry> AssetStateEntries;
		TMap<FAssetKey, int32> AssetKeyToIndex;
		TMap<FAssetKey, TSet<FPrimitiveComponentId>> ComponentIdsByAsset;

		using FAssetInfoBuffer = TPersistentStructuredBuffer<FDynamicWindAssetInfo>;
		using FAssetInfoUploader = TStructuredBufferScatterUploader<FDynamicWindAssetInfo>;
		FAssetInfoBuffer AssetInfosBuffer{1, TEXT("DynamicWind.AssetInfos")};
		TUniquePtr<FAssetInfoUploader> AssetInfoUploader;

		FSpanAllocator BoneBlockMapAllocator;
		using FBoneBlockMapBuffer = TPersistentStructuredBuffer<uint32>;
		using FBoneBlockMapUploader = TStructuredBufferScatterUploader<uint32>;
		FBoneBlockMapBuffer BoneBlockMapBuffer{1, TEXT("DynamicWind.BoneBlockMap")};
		TUniquePtr<FBoneBlockMapUploader> BoneBlockMapUploader;

		TArray<int32> PendingSeeds;
		TArray<TPair<uint32, uint32>> PendingSlotClears;
		TSet<int32> PendingInfoUploads;
		TMap<FAssetKey, TPair<uint64, FSkinningAssetBatchKey>> PendingOverrideRemoval;

		uint32 NextGeneration = 0;

		float ShedBandPhase[DYNAMIC_WIND_NUM_SHED_BANDS] = {};

		TSet<const FInstancedSkinningSceneExtensionProxy*> Primitives;
	};
	FState State;

#if STATS
	DynamicWind::Stats::FState StatsState;
#endif

	struct FPendingDemandReadback
	{
		TUniquePtr<FRHIGPUBufferReadback> Readback;
		int32 Stride;
		TArray<uint32> Generations;
#if UE_ENABLE_DEBUG_DRAWING
		uint64 EnqueueFrame = 0;
#endif

		FPendingDemandReadback(TUniquePtr<FRHIGPUBufferReadback>&& InReadback, int32 InStride)
			: Readback(MoveTemp(InReadback)), Stride(InStride)
		{}
	};
	TArray<FPendingDemandReadback> PendingDemandReadbacks;

	void PerAssetDemandDrainReadbacks();

	/** Copies pool occupancy and per-asset demand into an immutable snapshot for the on-screen readout.
	 *  Render thread; the HUD draws it on the game thread a frame later. No-ops when the HUD is off. */
	void PublishTracksSnapshot();
	void ProcessPendingOverrideRemovals();

	void AllocCommittedChunks(FState::FAssetStateEntry& Entry, uint32 FromCommitted, uint32 ToCommitted, uint32 NumBones);

	void ReconcileAssetState(float DeltaSeconds);

	void EnqueueDemandReadback(FRDGBuilder& GraphBuilder, FRDGBufferRef PerAssetDemandRDG);

#if UE_ENABLE_DEBUG_DRAWING
	FDynamicWindProviderDebugState Debug;

	/** True when the debug pipeline was requested and the permutations exist in the global shader map. */
	bool IsDebugPipelineActive() const;
	void EnqueueDebugPipelineReadback(FRDGBuilder& GraphBuilder, FRDGBufferRef DebugCountersRDG, bool bHasAssetAudit);
	void DrainDebugPipelineReadbacks();
#endif

	FDynamicWindParameters WindParameters = {};

	void RebuildForceHistory(double TimeSeconds);

	TArray<FDynamicWindForceSourceDesc> ForceSources;
	TMap<uint64, FDynamicWindForceSourceHistory> ForceSourceStates;
	TArray<FDynamicWindForce> Forces;
	TArray<FDynamicWindForceHistorySample> ForceHistory;
	FForceHistoryBuffer ForceHistoryBuffer{1, TEXT("DynamicWind.ForceHistory")};
	TUniquePtr<FForceHistoryUploader> ForceHistoryUploader;
	TArray<FDynamicWindForceTemporalEventData> TemporalEventData;
	FTemporalEventBuffer TemporalEventBuffer{1, TEXT("DynamicWind.TemporalEvents")};
	TUniquePtr<FTemporalEventUploader> TemporalEventUploader;
	TArray<FDynamicWindPushCapsule> PushCapsules;
	TArray<FDynamicWindExternalVolume> ExternalVolumes;

	/** Total size of the shared occupancy buffer across all volumes, accumulated as their layouts resolve. */
	uint32 ExternalOccupancyUints = 0;


	static uint32 ComputeRefineLevelFloor(
		const FMatrix44f& WorldToVolumeUV,
		const FIntVector& Resolution,
		uint32 NumLevels,
		float TargetWorldSize)
	{
		if (NumLevels == 0u || TargetWorldSize <= 0.0f)
		{
			return 0u;
		}

		const int32 AxisResolution[3] = { Resolution.X, Resolution.Y, Resolution.Z };
		float WidestCellWorldSize = 0.0f;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const FVector3f Column(
				WorldToVolumeUV.M[0][Axis], WorldToVolumeUV.M[1][Axis], WorldToVolumeUV.M[2][Axis]);

			const float UVPerWorldUnit = Column.Size() * float(FMath::Max(AxisResolution[Axis], 1));
			WidestCellWorldSize = FMath::Max(
				WidestCellWorldSize, 1.0f / FMath::Max(UVPerWorldUnit, UE_KINDA_SMALL_NUMBER));
		}

		const int32 Level = FMath::FloorToInt(FMath::Log2(TargetWorldSize / WidestCellWorldSize));
		return uint32(FMath::Clamp(Level, 0, int32(NumLevels) - 1));
	}

	template <typename TParameters>
	void SetDynamicWindExternalOccupancyParameters(
		TParameters& Parameters,
		bool bExternalVolumeCull,
		float RefineCellSizeMeters,
		uint32 ExternalVolumeMaxBlocksToWalk) const
	{
		for (int32 VolumeIndex = 0; VolumeIndex < DynamicWindMaxExternalVolumes; ++VolumeIndex)
		{
			const FDynamicWindExternalVolume* Volume = ExternalVolumes.IsValidIndex(VolumeIndex)
				? &ExternalVolumes[VolumeIndex]
				: nullptr;

			Parameters.ExternalWorldToVolumeUV[VolumeIndex] = Volume != nullptr ? Volume->WorldToVolumeUV : FMatrix44f::Identity;
			Parameters.ExternalVolumeRefineInfo[VolumeIndex] = FUintVector4(
				Volume != nullptr
					? ComputeRefineLevelFloor(
						Volume->WorldToVolumeUV, Volume->Resolution, Volume->NumOccupancyLevels,
						RefineCellSizeMeters * 100.0f)
					: 0u,
				0u, 0u, 0u);
			Parameters.ExternalResolution[VolumeIndex] = Volume != nullptr
				? FUintVector4(uint32(Volume->Resolution.X), uint32(Volume->Resolution.Y), uint32(Volume->Resolution.Z), Volume->NumOccupancyLevels)
				: FUintVector4(1, 1, 1, 0);

			for (int32 Level = 0; Level < DynamicWindOccupancyMaxLevels; ++Level)
			{
				Parameters.ExternalLevelInfo[VolumeIndex * DynamicWindOccupancyMaxLevels + Level] = Volume != nullptr
					? Volume->OccupancyLevelInfo[Level]
					: FUintVector4(1, 1, 1, 0);
			}
		}

		Parameters.NumExternalVolumes = bExternalVolumeCull
			? FMath::Min<uint32>(uint32(ExternalVolumes.Num()), uint32(DynamicWindMaxExternalVolumes))
			: 0u;
		Parameters.ExternalVolumeMaxBlocksToWalk = ExternalVolumeMaxBlocksToWalk;
	}

	uint64 LastSimulatedFrameNumber = 0u;

	struct FWindParameterResolver
	{
		void Resolve(uint64 CurrentFrame, float DeltaSeconds, const FDynamicWindParameters& Parameters, float& OutWindSpeed, float& OutWindAmplitude);
		float GetBlendedAmplitude() const { return BlendedAmplitude; }

	private:
		float BlendedSpeed = -1.0f;
		float BlendedAmplitude = -1.0f;
		uint64 LastResolvedFrame = 0u;
		float CachedSpeed = 0.0f;
		float CachedAmplitude = 0.0f;
	};
	FWindParameterResolver WindResolver;

	bool bIsRegistered = false;

	static TMap<const FScene*, FDynamicWindTransformProvider*> SceneProviderMap;
};