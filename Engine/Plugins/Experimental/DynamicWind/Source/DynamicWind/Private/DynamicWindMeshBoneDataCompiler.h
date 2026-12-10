// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#if WITH_EDITOR

#include "IAssetCompilingManager.h"
#include "UObject/WeakObjectPtr.h"
#include "DerivedDataCache.h"
#include "DerivedDataRequestOwner.h"
#include "DerivedDataValue.h"
#include "DynamicWindSkeletalData.h"

class FAsyncCompilationNotification;
class UDynamicWindSkeletalData;
class FQueuedThreadPool;
enum class EQueuedWorkPriority : uint8;

namespace UE::DynamicWind
{
	struct FMeshAssemblySnapshot;

	struct FDynamicWindBakeSkeletonSnapshot
	{
		TArray<uint8> TrunkFlags;
		TArray<int32> ParentIndices;
		TArray<FVector3f> BindPosePositions;
		TArray<FDynamicWindAuthoredBoneStructure> AuthoredBoneStructure;
		bool bIncludeAssemblyGeometry = false;
		float Density = UE::DynamicWind::DefaultWoodDensityKgPerM3;
		float LeafArealDensity = UE::DynamicWind::DefaultLeafArealDensityKgPerM2;
		float LeafOpticalDepth = UE::DynamicWind::DefaultLeafOpticalDepth;
	};
}

/** Finalize structural sections and raw modal data after mesh analysis. Shared by the bake and automation tests. */
void DynamicWindBuildBakedModalInputs(
	TArray<FDynamicWindMeshBoneData>& BoneData,
	const UE::DynamicWind::FDynamicWindBakeSkeletonSnapshot& Snapshot);

class FDynamicWindMeshBoneDataCompilingManager : public IAssetCompilingManager
{
public:
	static FDynamicWindMeshBoneDataCompilingManager& Get();

	int32 GetNumRemainingAssets() const override;

	void AddSkeletalData(UDynamicWindSkeletalData* SkeletalData);

	void FinishCompilation(TArrayView<UDynamicWindSkeletalData* const> SkeletalDatas);

	void FinishAllCompilation() override;

	EQueuedWorkPriority GetBasePriority(UDynamicWindSkeletalData* InSkeletalData) const;
	FQueuedThreadPool* GetThreadPool() const;

	void Shutdown() override;

private:
	friend class FAssetCompilingManager;

	FDynamicWindMeshBoneDataCompilingManager();

	FName GetAssetTypeName() const override;
	FTextFormat GetAssetNameFormat() const override;
	TArrayView<FName> GetDependentTypeNames() const override;
	void ProcessAsyncTasks(bool bLimitExecutionTime = false) override;

	void PostCompilation(UDynamicWindSkeletalData* SkeletalData);
	void PostCompilation(TArrayView<UDynamicWindSkeletalData* const> SkeletalDatas);

	void ProcessSkeletalDatas(bool bLimitExecutionTime, int32 MinBatchSize = 1);
	void UpdateCompilationNotification();

	void OnPostReachabilityAnalysis();
	FDelegateHandle PostReachabilityAnalysisHandle;

	TSet<TWeakObjectPtr<UDynamicWindSkeletalData>> RegisteredSkeletalDatas;
	TUniquePtr<FAsyncCompilationNotification> Notification;
};

class FDynamicWindMeshBoneDataAsyncCacheTask
{
public:
	FDynamicWindMeshBoneDataAsyncCacheTask(
		const FIoHash& InKeyHash,
		TArray<FDynamicWindMeshBoneData>* InTargetData,
		UDynamicWindSkeletalData& InSkeletalData,
		const class ITargetPlatform* InTargetPlatform,
		bool bForCook,
		TUniquePtr<UE::DynamicWind::FMeshAssemblySnapshot> InAssemblySnapshot,
		TUniquePtr<UE::DynamicWind::FDynamicWindBakeSkeletonSnapshot> InSkeletonSnapshot,
		bool bInAssemblyGatherFailed);

	~FDynamicWindMeshBoneDataAsyncCacheTask();

	void Wait();
	bool WaitWithTimeout(float TimeLimitSeconds);
	bool Poll();
	void Cancel();

	bool                   WasAbortedWhileCompiling() const;
	bool                   HasBaseMeshOnlyResult()    const;
	const ITargetPlatform* GetTargetPlatform()         const;
	bool                   IsForCook()                 const;
	FIoHash                GetKeyHash()                const;

private:
	friend class FDynamicWindMeshBoneDataAsyncBuildWorker;

	void BeginCache(const FIoHash& InKeyHash);
	void EndCache(UE::DerivedData::FCacheGetValueResponse&& Response);
	bool BuildData(const UE::FSharedString& Name, const UE::DerivedData::FCacheKey& Key);

	struct FImpl;
	TUniquePtr<FImpl> Impl;
};

#endif // WITH_EDITOR
