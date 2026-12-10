// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/EnumClassFlags.h"
#include "SpanAllocator.h"
#include "Containers/Map.h"
#include "Containers/Ticker.h"
#include "SceneExtensions.h"
#include "Skinning/SkinningTransformProvider.h"
#include "SkinningDefinitions.h"
#include "RendererPrivateUtils.h"
#include "InstanceCulling/InstanceCullingManager.h"
#include "Matrix3x4.h"
#include "Delegates/DelegateCombinations.h"
#include "Delegates/Delegate.h"
#include "SkeletalMeshUpdater.h"
#include "SceneRendering.h"

class FSkinningSceneParameters;
struct FGPUSceneWriteDelegateParams;

class FSkinnedSceneProxy;

// Packed-offset buffers that can overflow their header bitfield.
enum class ESkinningBufferOverflow : uint8
{
	None        = 0,
	ObjectSpace = 1 << 0,
	Hierarchy   = 1 << 1,
	Transform   = 1 << 2,
};
ENUM_CLASS_FLAGS(ESkinningBufferOverflow);


// Resolves a monotonic FGameTime for scene-update passes that have no authoritative per-view-family
// time (e.g. changeset-less FScene::Update flushes, as issued by Movie Render Graph). When an
// authoritative time is supplied it is used directly and its time-dilation ratio is cached; otherwise
// the gap is estimated from measured wall-clock time and the last known ratio, so callers always see
// continuous, non-dropped elapsed time instead of a skipped or zeroed update.
class FSceneTimeTracker
{
public:
	FGameTime ResolveCurrentTime(const FGameTime* AuthoritativeTime)
	{
		const double NowRealSeconds = FPlatformTime::Seconds();
		const double RealDeltaSeconds = bHasPreviousUpdate ? (NowRealSeconds - PreviousRealSeconds) : 0.0;
		PreviousRealSeconds = NowRealSeconds;
		bHasPreviousUpdate = true;

		if (AuthoritativeTime != nullptr)
		{
			if (AuthoritativeTime->GetDeltaRealTimeSeconds() > 0.0f)
			{
				CachedTimeDilation = AuthoritativeTime->GetTimeDilation();
			}
			AccumulatedRealSeconds = AuthoritativeTime->GetRealTimeSeconds();
			AccumulatedWorldSeconds = AuthoritativeTime->GetWorldTimeSeconds();
			return *AuthoritativeTime;
		}

		const float EstimatedWorldDelta = (float)RealDeltaSeconds * CachedTimeDilation;
		AccumulatedRealSeconds += RealDeltaSeconds;
		AccumulatedWorldSeconds += EstimatedWorldDelta;

		return FGameTime::CreateDilated(AccumulatedRealSeconds, (float)RealDeltaSeconds, AccumulatedWorldSeconds, EstimatedWorldDelta);
	}

private:
	double PreviousRealSeconds = 0.0;
	double AccumulatedRealSeconds = 0.0;
	double AccumulatedWorldSeconds = 0.0;
	float CachedTimeDilation = 1.0f;
	bool bHasPreviousUpdate = false;
};

class FSkinningSceneExtension : public ISceneExtension, public ISkinningSceneExtension
{
	DECLARE_SCENE_EXTENSION(RENDERER_API, FSkinningSceneExtension);
	struct FHeaderData;

public:
	class FUpdater;

	class FRenderer : public ISceneExtensionRenderer
	{
		DECLARE_SCENE_EXTENSION_RENDERER(FRenderer, FSkinningSceneExtension);
	
	public:
		FRenderer(FSceneRendererBase& InSceneRenderer, FSkinningSceneExtension& InSceneData)
			: ISceneExtensionRenderer(InSceneRenderer)
			, SceneData(&InSceneData)
			, ViewFamily(*InSceneRenderer.GetViewFamily())
		{}

		virtual void UpdateViewData(FRDGBuilder& GraphBuilder, const FRendererViewDataManager& ViewDataManager) override;

		virtual void UpdateSceneUniformBuffer(FRDGBuilder& GraphBuilder, FSceneUniformBuffer& Buffer) override;

	private:
		FSkinningSceneExtension* SceneData = nullptr;
		const FSceneViewFamily& ViewFamily;
		FRDGBufferSRVRef BatchAnimSlotUsageSRV = nullptr;
	};

	friend class FUpdater;

	static bool ShouldCreateExtension(FScene& InScene);

	explicit FSkinningSceneExtension(FScene& InScene);
	virtual ~FSkinningSceneExtension();

	virtual void InitExtension(FScene& InScene) override;

	virtual ISceneExtensionUpdater* CreateUpdater() override;
	virtual ISceneExtensionRenderer* CreateRenderer(FSceneRendererBase& InSceneRenderer, const FEngineShowFlags& EngineShowFlags) override;

	RENDERER_API void GetSkinnedPrimitives(TArray<FPrimitiveSceneInfo*>& OutPrimitives) const;

	RENDERER_API static const FSkinningTransformProvider::FProviderId& GetRefPoseProviderId();
	RENDERER_API static const FSkinningTransformProvider::FProviderId& GetMeshObjectProviderId();

	//~ Begin ISkinningSceneExtension Interface
	virtual void RegisterUniqueAnimationCountOverride(const FSkinningAssetBatchKey& Key, uint32 NewCount) override;
	virtual void UnregisterUniqueAnimationCountOverride(const FSkinningAssetBatchKey& Key) override;
	virtual uint32 GetUniqueAnimationCount(const FSkinningAssetBatchKey& Key) const override;
	//~ End ISkinningSceneExtension Interface

private:
	enum ETask : uint32
	{
		FreeBufferSpaceTask,
		InitHeaderDataTask,
		InitUpdateListTask,
		AllocBufferSpaceTask,
		UploadHeaderDataTask,
		UploadHierarchyDataTask,
		UploadTransformDataTask,

		NumTasks
	};

	struct FHeaderData
	{
		FPrimitiveSceneInfo* PrimitiveSceneInfo	= nullptr;
		FSkinningSceneExtensionProxy* Proxy     = nullptr;
		const FSkeletalMeshObject* MeshObject   = nullptr;
		FGuid ProviderId;
		FSkinningAssetBatchKey BatchKey;
		uint32 UpdateCounter                     = 0;
		uint32 InstanceSceneDataOffset           = 0;
		uint32 NumInstanceSceneDataEntries       = 0;
		uint32 BoneMapBufferOffset               = INDEX_NONE;
		uint32 BoneMapBufferCount                = 0;
		uint32 ObjectSpaceBufferOffset           = INDEX_NONE;
		uint32 ObjectSpaceBufferCount            = 0;
		uint32 HierarchyBufferOffset             = INDEX_NONE;
		uint32 HierarchyBufferCount              = 0;
		uint32 TransformBufferOffset             = INDEX_NONE;
		uint32 TransformBufferCount              = 0;
		uint32 PreviousTransformBufferOffset     = INDEX_NONE;
		uint32 PreviousTransformBufferCount      = 0;
		uint32 UniqueAnimationCount              = 1;
		uint16 MaxTransformCount                 = 0;
		uint16 MaxBoneMapCount                   = 0;
		uint16 MaxBoneHierarchyCount             = 0;
		uint16 MaxObjectSpaceCount               = 0;
		EDirtyBoneTransforms DirtyBoneTransforms = EDirtyBoneTransforms::All;
		uint8  MaxInfluenceCount                 = 0;
		uint8  bVertexFactoryDirty               = false; // Separate byte due to write by task
		uint8  bHasScale : 1                     = false;
		uint8  bIsBatched : 1                    = false;
		uint8  bIsInstanced : 1                  = false;
		uint8  bIsRefPose : 1                    = false;
		uint8  bIsNanite : 1                     = false;
		uint8  CurrentTransformSlot : 1          = 0;
		uint8  bRefPoseFallback : 1             = false;

		FSkinningAssetBatchKey GetBatchKey() const
		{
			return BatchKey;
		}

		FSkinningHeader Pack() const
		{
			Validate();

			FSkinningHeader Output;

			if (bRefPoseFallback)
			{
				FMemory::Memzero(&Output, sizeof(Output));
				Output.HierarchyBufferOffset	= SKINNING_BUFFER_HIERARCHY_OFFSET_INVALID;
				Output.TransformBufferOffset	= SKINNING_BUFFER_TRANSFORM_OFFSET_INVALID;
				Output.ObjectSpaceBufferOffset	= SKINNING_BUFFER_OBJECT_SPACE_OFFSET_INVALID;
				Output.bIsRefPose				= true;
				return Output;
			}

			Output.HierarchyBufferOffset	= HierarchyBufferOffset;
			Output.TransformBufferOffset	= TransformBufferOffset;
			Output.ObjectSpaceBufferOffset	= ObjectSpaceBufferOffset != INDEX_NONE ? ObjectSpaceBufferOffset : 0;
			Output.MaxTransformCount		= MaxTransformCount;
			Output.MaxInfluenceCount		= MaxInfluenceCount;
			Output.bHasScale				= bHasScale;
			Output.bIsRefPose				= bIsRefPose;
			Output.CurrentTransformSlot		= CurrentTransformSlot;
			return Output;
		}

		void Validate() const
		{
			if (bRefPoseFallback)
			{
				// Offsets were released; Pack emits a zeroed header, so there is nothing to validate.
				return;
			}

			check(TransformBufferOffset	<= SKINNING_BUFFER_TRANSFORM_OFFSET_MAX);
			check(HierarchyBufferOffset == INDEX_NONE || HierarchyBufferOffset <= SKINNING_BUFFER_HIERARCHY_OFFSET_MAX);
			check(ObjectSpaceBufferOffset == INDEX_NONE || ObjectSpaceBufferOffset <= SKINNING_BUFFER_OBJECT_SPACE_OFFSET_MAX);
			check(MaxInfluenceCount		<= SKINNING_BUFFER_INFLUENCE_MAX);
		}
	};

	class FBuffers
	{
	public:
		FBuffers();

		TPersistentByteAddressBuffer<FSkinningHeader> HeaderDataBuffer;
		TPersistentByteAddressBuffer<uint32> PrimitiveToBatchBuffer;
		TPersistentByteAddressBuffer<uint32> BoneMapBuffer;
		TPersistentByteAddressBuffer<uint32> BoneHierarchyBuffer;
		TPersistentByteAddressBuffer<float> BoneObjectSpaceBuffer;
		FPersistentCompressedBoneTransformBuffer TransformDataBuffer;
		FRHIBuffer* TransformDataBufferRHI = nullptr;
		TRefCountPtr<FRHIShaderResourceView> TransformDataBufferSRV;
	};
	
	class FUploader
	{
	public:
		TByteAddressBufferScatterUploader<FSkinningHeader> HeaderDataUploader;
		TByteAddressBufferScatterUploader<uint32> PrimitiveToBatchUploader;
		TByteAddressBufferScatterUploader<uint32> BoneMapUploader;
		TByteAddressBufferScatterUploader<uint32> BoneHierarchyUploader;
		TByteAddressBufferScatterUploader<float> BoneObjectSpaceUploader;
		FCompressedBoneTransformBufferScatterUploader TransformDataUploader;
	};
	
	bool IsEnabled() const { return Buffers.IsValid(); }
	void SetEnabled(bool bEnabled);

	void FinishSkinningBufferUpload(
		FRDGBuilder& GraphBuilder,
		FSkinningSceneParameters* OutParams = nullptr,
		bool bUpdateStats = false
	);

	void PerformSkinning(
		FSkinningSceneParameters& Parameters,
		FRDGBuilder& GraphBuilder,
		const FGameTime& CurrentTime,
		FRDGBufferSRVRef BatchAnimSlotUsageSRV,
		ESkinningProviderPhase Phase
	);

	bool HasProvidersForPhase(ESkinningProviderPhase Phase);

	void ResolveAttachments(FRDGBuilder& GraphBuilder);

	bool ProcessBufferDefragmentation();

	UWorld* GetWorld() const;

	// Wait for tasks that modify HeaderData - after this the size and main fields do not change.
	void WaitForHeaderDataUpdateTasks() const;

	bool HasUpdatedThisFrame() const
	{
		return LastUpdateFrameNumber == GFrameNumberRenderThread;
	}

private:
	bool GetHeaderFromMeshObject(const FSkeletalMeshObject* MeshObject, FHeaderData*& OutHeaderData, int32& OutPrimitiveIndex);

	FSpanAllocator BoneMapAllocator;
	FSpanAllocator BoneHierarchyAllocator;
	FSpanAllocator ObjectSpaceAllocator;
	FSpanAllocator TransformAllocator;
	FSpanAllocator BatchIndexAllocator;
	TSparseArray<FHeaderData> HeaderDatas;
	TSet<int32> AllocatedHeaderDataIndices;
	TSet<int32> UnbatchedInstancedHeaderDataIndices;
	TBitArray<> RefPoseFallbackHeaderDataIndices;
	bool bBufferSpaceFreed = false;
	struct FBatchHeaderEntry
	{
		FHeaderData    HeaderData;
		TArray<int32>  PrimitiveIndices;
		uint32         BatchIndex = INDEX_NONE;
	};
	TMap<FSkinningAssetBatchKey, FBatchHeaderEntry> BatchHeaderDatas;
	TMap<FSkinningAssetBatchKey, uint32> UniqueAnimationCountOverrides;

	void ResizeBatchAnimationCount(FBatchHeaderEntry& Entry, uint32 NewCount);

	TUniquePtr<FBuffers> Buffers;
	TUniquePtr<FUploader> Uploader;
	TStaticArray<UE::Tasks::FTask, NumTasks> TaskHandles;
	uint32 UpdateCounter = 0;
	uint32 LastUpdateFrameNumber = 0;
	ESkinningBufferOverflow OverflowedBuffers = ESkinningBufferOverflow::None;
	ESkinningBufferOverflow PreviousOverflowedBuffers = ESkinningBufferOverflow::None;
	int32 VertexFactoryUpdateRequests = 0;
	TArray<int32> VertexFactoryUpdateList;
	bool bVertexFactoryFullUpload = false;

	bool Tick(float DeltaTime);

	struct FTickState : public FRefCountedObject
	{
		FVector CameraLocation = FVector::ZeroVector;
	};

	TRefCountPtr<FTickState> TickState{ new FTickState };
	FTSTicker::FDelegateHandle UpdateTimerHandle;

	TWeakObjectPtr<UWorld> WorldRef;
	FSceneTimeTracker SkinningTimeTracker;

public:
	RENDERER_API static void ProvideRefPoseTransforms(FSkinningTransformProvider::FProviderContext& Context);
	RENDERER_API static void ProvideMeshObjectTransforms(FSkinningTransformProvider::FProviderContext& Context);
};

class FSkinningSceneExtension::FUpdater : public ISceneExtensionUpdater
{
	DECLARE_SCENE_EXTENSION_UPDATER(FUpdater, FSkinningSceneExtension);

public:
	FUpdater(FSkinningSceneExtension& InSceneData);

	virtual void End();
	virtual void PreSceneUpdate(FRDGBuilder& GraphBuilder, const FScenePreUpdateChangeSet& ChangeSet) override;
	virtual void PostSceneUpdate(FRDGBuilder& GraphBuilder, const FScenePostUpdateChangeSet& ChangeSet) override;
	virtual void PostGPUSceneUpdate(FRDGBuilder& GraphBuilder) override;

	void PostMeshUpdate(FRDGBuilder& GraphBuilder, const TConstArrayView<FPrimitiveSceneInfo*>& SceneInfosWithStaticDrawListUpdate, const FSkeletalMeshUpdater::FSubmitData* SkeletalMeshSubmitData);

	void PerformSkinningSceneUpdate(FRDGBuilder& GraphBuilder, const FGameTime* CurrentTime);

private:
	void AddHeaderUpdate(FHeaderData& HeaderData, int32 PrimitiveIndex);

	FSkinningSceneExtension* SceneData = nullptr;
	TConstArrayView<FPrimitiveSceneInfo*> AddedList;
	TArray<int32, FSceneRenderingArrayAllocator> AllocationUpdateList;
	TArray<int32, FSceneRenderingArrayAllocator> HeaderDataUpdateList;
	const bool bEnableAsync = true;
	bool bForceFullUpload = false;
	bool bDefragging = false;

	TStaticArray<UE::Tasks::FTask, FSkinningSceneExtension::ETask::NumTasks> TaskHandles;

	void SetTaskHandle(ETask TaskType, const UE::Tasks::FTask& Task)
	{
		SceneData->TaskHandles[TaskType] = Task;
		TaskHandles[TaskType] = Task;
	}

	friend FSkinningSceneExtension;
};
