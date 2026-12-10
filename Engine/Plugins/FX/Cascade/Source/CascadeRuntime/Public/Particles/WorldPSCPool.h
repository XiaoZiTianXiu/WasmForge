// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "FXCommon.h"
#include "WorldPSCPool.generated.h"

class UParticleSystemComponent;
class UParticleSystem;

#define ENABLE_PSC_POOL_DEBUGGING (!UE_BUILD_SHIPPING)

USTRUCT()
struct FPSCPoolElem
{
	GENERATED_BODY()

	UPROPERTY(transient)
	TObjectPtr<UParticleSystemComponent> PSC;

	float LastUsedTime;

	FPSCPoolElem()
		: PSC(nullptr), LastUsedTime(0.0f)
	{

	}
	FPSCPoolElem(UParticleSystemComponent* InPSC, float InLastUsedTime)
		: PSC(InPSC), LastUsedTime(InLastUsedTime)
	{

	}
};


USTRUCT()
struct FPSCPool
{
	GENERATED_BODY()

	//Collection of all currently allocated, free items ready to be grabbed for use.
	//TODO: Change this to a FIFO queue to get better usage. May need to make this whole class behave similar to TCircularQueue.
	UPROPERTY(transient)
	TArray<FPSCPoolElem> FreeElements;

#if ENABLE_PSC_POOL_DEBUGGING
	//Array of currently in flight components that will auto release.
	TArray<TWeakObjectPtr<UParticleSystemComponent>> InUseComponents_Auto;

	//Array of currently in flight components that need manual release.
	TArray<TWeakObjectPtr<UParticleSystemComponent>> InUseComponents_Manual;
	
	/** Keeping track of max in flight systems to help inform any future pre-population we do. */
	int32 MaxUsed = 0;
#endif

public:

	void Cleanup();

	/** Gets a PSC from the pool ready for use. */
	UParticleSystemComponent* Acquire(UWorld* World, UParticleSystem* Template, EPSCPoolMethod PoolingMethod);
	/** Returns a PSC to the pool. */
	void Reclaim(UParticleSystemComponent* PSC, const float CurrentTimeSeconds);

	/** Kills any components that have not been used since the passed KillTime. */
	void KillUnusedComponents(float KillTime, UParticleSystem* Template);

	int32 NumComponents() { return FreeElements.Num(); }
};

USTRUCT()
struct FWorldPSCPool
{
	GENERATED_BODY()

private:
	UPROPERTY()
	TMap<TObjectPtr<UParticleSystem>, FPSCPool> WorldParticleSystemPools;

	float LastParticleSytemPoolCleanTime;

	/** Cached world time last tick just to avoid us needing the world when reclaiming systems. */
	float CachedWorldTime;
public:

	CASCADERUNTIME_API FWorldPSCPool();
	CASCADERUNTIME_API ~FWorldPSCPool();

	CASCADERUNTIME_API void Cleanup(UWorld* World);

	CASCADERUNTIME_API UParticleSystemComponent* CreateWorldParticleSystem(UParticleSystem* Template, UWorld* World, EPSCPoolMethod PoolingMethod);

	/** Called when an in-use particle component is finished and wishes to be returned to the pool. */
	CASCADERUNTIME_API void ReclaimWorldParticleSystem(UParticleSystemComponent* PSC);

	/** Dumps the current state of the pool to the log. */
	CASCADERUNTIME_API void Dump();
};
