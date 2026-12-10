// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Engine/StreamableManager.h"
#include "IAnimationProvider.h"
#include "IGameplayProvider.h"
#include "IRewindDebuggerExtension.h"
#include "RewindDebuggerSettings.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/WeakObjectPtr.h"


namespace TraceServices
{
	struct FFrame;
}

class UAnimInstance;

// Rewind debugger extension for animation support
//  replay of animated pose data
//  updating animation blueprint debugger

class FRewindDebuggerAnimation : public IRewindDebuggerExtension
{
public:

	FRewindDebuggerAnimation();
	virtual ~FRewindDebuggerAnimation();
	void Initialize();
	void Shutdown();

	virtual void Update(float DeltaTime, IRewindDebugger* RewindDebugger) override;
	virtual void Clear(IRewindDebugger* RewindDebugger) override;
	virtual FString GetName() { return TEXT("RewindDebuggerAnimation"); }
	
	void OnPIEResumed(bool bSimulating);
	void OnPIEStopped(bool bSimulating);
	void OnPIESingleStepped(bool bSimulating);

	UAnimInstance* GetDebugAnimInstance(uint64 ObjectId);

	static FRewindDebuggerAnimation* GetInstance() { return Instance; }
private:
	void ClearSpawnedComponents();

	/**
	 * Applies the pose recorded for Frame to MeshComponent, assigning the recorded skeletal mesh first when bApplyMesh is set.
	 * Returns true only when bApplyMesh is set and the recorded skeletal mesh was assigned or could not be resolved.
	 * While the skeletal mesh, or the skeleton used as its fallback, is still loading,
	 * returns false without applying the pose.
	 */
	bool ApplyPoseToMesh(const class IAnimationProvider* AnimationProvider, const IGameplayProvider* GameplayProvider, const TraceServices::FFrame& Frame,
		const IAnimationProvider::SkeletalMeshPoseTimeline& TimelineData, USkeletalMeshComponent* MeshComponent, uint64 ObjectId, bool bQueueForReset, bool bApplyMesh);

	/**
	 * Returns the asset when it is already in memory.
	 * Otherwise starts loading it asynchronously, returns null, and sets bOutPending until that load completes.
	 * Assets whose load completed without producing an object are remembered as missing and not requested again.
	 */
	UObject* FindOrRequestAsset(const FSoftObjectPath& AssetPath, bool& bOutPending);
	void OnAssetLoadCompleted(FSoftObjectPath AssetPath);
	void ReleaseAssetLoads();
	
	struct FMeshComponentResetData
	{
		TWeakObjectPtr<USkeletalMeshComponent> Component;
		FTransform RelativeTransform;
		int ForcedLod = -1;
		bool bIsVisible = true;
	};

	struct FSpawnedMeshComponentInfo
	{
		// mesh component object id
		uint64 id;
		// actor to hold the mesh component
		TWeakObjectPtr<AActor> Actor;
		// mesh
		TObjectPtr<USkeletalMeshComponent> Component;
		// set once the recorded skeletal mesh has been assigned or could not be resolved
		bool bMeshApplied = false;
	};
	
	struct FSpawnedAnimInstanceInfo
	{
		// AnimInstance id
		uint64 id;
		// Data used for anim BP debugging
		TWeakObjectPtr<UAnimInstance> AnimInstance;
	};
	
	FSpawnedMeshComponentInfo* SpawnMesh(uint64 ObjectId, const IGameplayProvider* GameplayProvider);
	UAnimInstance* SpawnAnimInstance(uint64 ObjectId, const IGameplayProvider* GameplayProvider);

	TMap<uint64, FSpawnedMeshComponentInfo> SpawnedMeshComponents;
	TMap<uint64, FSpawnedAnimInstanceInfo> SpawnedAnimInstances;

	TMap<uint64, FMeshComponentResetData> MeshComponentsToReset;
	double LastScrubTime = -1;

	FStreamableManager StreamableManager;
	// Handles are kept until the recording is cleared so each streamed asset stays referenced until an update assigns it.
	TMap<FSoftObjectPath, TSharedPtr<FStreamableHandle>> AssetLoadHandles;
	TSet<FSoftObjectPath> MissingAssets;

	RewindDebugger::FObjectId TargetActorMeshId;
	RewindDebugger::FObjectId TargetActorIdForMesh;
	TOptional<FVector> TargetActorPosition;

	static FRewindDebuggerAnimation* Instance;
};
