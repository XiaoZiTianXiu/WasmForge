// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Particles/ParticlePerfStats.h"
#include "PSOPrecache.h"
#include "UObject/ObjectKey.h"

#include "FXSystemAsset.generated.h"

using FMaterialPSOPrecacheRequestID = uint32;

UCLASS(Abstract, MinimalAPI, BlueprintType)
class UFXSystemAsset : public UObject
{
	GENERATED_UCLASS_BODY()
public:
	UFXSystemAsset() {}

	/** Max number of components of this system to keep resident in the world component pool. */
	UPROPERTY(EditAnywhere, Category = Performance, AdvancedDisplay)
	uint32 MaxPoolSize = 0;
	//TODO: Allow pool size overriding per world and possibly implement some preallocation too.

	/**
	* How many instances we should use to initially prime the pool.
	* This can amortize runtime activation cost by moving it to load time.
	* Use with care as this could cause large hitches for systems loaded/unloaded during play rather than at level load.
	*/
	UPROPERTY(EditAnywhere, Category = Performance, AdvancedDisplay)
	uint32 PoolPrimeSize = 0;

#if WITH_PER_SYSTEM_PARTICLE_PERF_STATS
	mutable FParticlePerfStats* ParticlePerfStats = nullptr;
#endif

	virtual void PrecacheAssetPSOs() {};
	const bool HasLaunchedPSOPrecaching() const { return PSOPrecachingLaunched; }
	const FGraphEventRef& GetPrecachePSOsEvent() const { return PrecachePSOsEvent; }
	const TArray<FMaterialPSOPrecacheRequestID>& GetMaterialPSOPrecacheRequestIDs() const { return MaterialPSOPrecacheRequestIDs; }
	ENGINE_API bool IsLoadingPSOCache(UMaterialInterface* Material) const;

protected:

	ENGINE_API void LaunchPSOPrecachingInternal(const FMaterialInterfacePSOPrecacheParamsList& PSOPrecacheParamsList);

	bool PSOPrecachingLaunched = false;
	FGraphEventRef PrecachePSOsEvent;
	TArray<FMaterialPSOPrecacheRequestID> MaterialPSOPrecacheRequestIDs;
	TMap<FObjectKey, FGraphEventArray> MaterialPSORequests;
};
