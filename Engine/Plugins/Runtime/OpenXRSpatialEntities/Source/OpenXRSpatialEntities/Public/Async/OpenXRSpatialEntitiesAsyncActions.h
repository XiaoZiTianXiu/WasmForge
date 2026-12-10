// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "OpenXRSpatialEntitiesTypes.h"
#include "OpenXRSpatialEntitiesAsyncActions.generated.h"

class UOpenXRSpatialAnchor;

// Game-thread completion delegates for the latent BP nodes.

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOpenXRPersistAnchorAsyncOutputDelegate,
	EOpenXRSpatialPersistResult, Result, FOpenXRSpatialUuid, Uuid);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOpenXRUnpersistAnchorAsyncOutputDelegate,
	EOpenXRSpatialPersistResult, Result);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOpenXRLoadPersistedAnchorAsyncOutputDelegate,
	EOpenXRSpatialPersistResult, Result, UOpenXRSpatialAnchor*, Anchor);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOpenXREnumeratePersistedAnchorsAsyncOutputDelegate,
	EOpenXRSpatialPersistResult, Result, const TArray<FOpenXRSpatialUuid>&, Uuids);

/** BP node with Success/Failed exec pins. OnFailed fires for every non-Success Result. */
UCLASS(MinimalAPI)
class UOpenXRPersistAnchorAsyncAction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable)
	FOpenXRPersistAnchorAsyncOutputDelegate OnSuccess;

	UPROPERTY(BlueprintAssignable)
	FOpenXRPersistAnchorAsyncOutputDelegate OnFailed;

	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities", meta = (
		BlueprintInternalUseOnly = "true",
		WorldContext = "WorldContextObject",
		DisplayName = "Persist Spatial Anchor"))
	static OPENXRSPATIALENTITIES_API UOpenXRPersistAnchorAsyncAction* PersistSpatialAnchor(
		UObject* WorldContextObject, UOpenXRSpatialAnchor* Anchor);

	virtual void Activate() override;

private:
	UFUNCTION()
	void HandleCompleted(EOpenXRSpatialPersistResult Result, FOpenXRSpatialUuid Uuid);

	UPROPERTY(Transient)
	TObjectPtr<UOpenXRSpatialAnchor> InputAnchor;
};

UCLASS(MinimalAPI)
class UOpenXRUnpersistAnchorAsyncAction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable) FOpenXRUnpersistAnchorAsyncOutputDelegate OnSuccess;
	UPROPERTY(BlueprintAssignable) FOpenXRUnpersistAnchorAsyncOutputDelegate OnFailed;

	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities", meta = (
		BlueprintInternalUseOnly = "true",
		WorldContext = "WorldContextObject",
		DisplayName = "Unpersist Spatial Anchor"))
	static OPENXRSPATIALENTITIES_API UOpenXRUnpersistAnchorAsyncAction* UnpersistSpatialAnchor(
		UObject* WorldContextObject, FOpenXRSpatialUuid Uuid);

	virtual void Activate() override;

private:
	UFUNCTION()
	void HandleCompleted(EOpenXRSpatialPersistResult Result);

	UPROPERTY(Transient)
	FOpenXRSpatialUuid InputUuid;
};

/** On success the anchor is registered with the subsystem before the exec pin fires. */
UCLASS(MinimalAPI)
class UOpenXRLoadPersistedAnchorAsyncAction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable) FOpenXRLoadPersistedAnchorAsyncOutputDelegate OnSuccess;
	UPROPERTY(BlueprintAssignable) FOpenXRLoadPersistedAnchorAsyncOutputDelegate OnFailed;

	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities", meta = (
		BlueprintInternalUseOnly = "true",
		WorldContext = "WorldContextObject",
		DisplayName = "Load Persisted Spatial Anchor"))
	static OPENXRSPATIALENTITIES_API UOpenXRLoadPersistedAnchorAsyncAction* LoadPersistedSpatialAnchor(
		UObject* WorldContextObject, FOpenXRSpatialUuid Uuid);

	virtual void Activate() override;

private:
	UFUNCTION()
	void HandleCompleted(EOpenXRSpatialPersistResult Result, UOpenXRSpatialAnchor* Anchor);

	UPROPERTY(Transient)
	FOpenXRSpatialUuid InputUuid;
};

UCLASS(MinimalAPI)
class UOpenXREnumeratePersistedAnchorsAsyncAction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable) FOpenXREnumeratePersistedAnchorsAsyncOutputDelegate OnSuccess;
	UPROPERTY(BlueprintAssignable) FOpenXREnumeratePersistedAnchorsAsyncOutputDelegate OnFailed;

	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities", meta = (
		BlueprintInternalUseOnly = "true",
		WorldContext = "WorldContextObject",
		DisplayName = "Enumerate Persisted Spatial Anchors"))
	static OPENXRSPATIALENTITIES_API UOpenXREnumeratePersistedAnchorsAsyncAction* EnumeratePersistedSpatialAnchors(
		UObject* WorldContextObject);

	virtual void Activate() override;

private:
	UFUNCTION()
	void HandleCompleted(EOpenXRSpatialPersistResult Result, const TArray<FOpenXRSpatialUuid>& Uuids);
};

/**
 * Completes when both contexts (spatial + persistence) are ready. Fires
 * OnFailed if IsSpatialEntitiesSupported() is false at Activate time -
 * the gate is per-system and cannot flip later.
 */
UCLASS(MinimalAPI)
class UOpenXRWaitForSpatialEntitiesReadyAsyncAction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOpenXRSpatialReadyDelegate);

	UPROPERTY(BlueprintAssignable) FOpenXRSpatialReadyDelegate OnReady;
	UPROPERTY(BlueprintAssignable) FOpenXRSpatialReadyDelegate OnFailed;

	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities", meta = (
		BlueprintInternalUseOnly = "true",
		WorldContext = "WorldContextObject",
		DisplayName = "Wait For Spatial Entities Ready"))
	static OPENXRSPATIALENTITIES_API UOpenXRWaitForSpatialEntitiesReadyAsyncAction* WaitForSpatialEntitiesReady(
		UObject* WorldContextObject);

	virtual void Activate() override;
	virtual void SetReadyToDestroy() override;

private:
	bool Tick(float DeltaTime);

	FTSTicker::FDelegateHandle TickerHandle;
};

/** Creates an anchor and resolves once the runtime reports Tracking at least once. */
UCLASS(MinimalAPI)
class UOpenXRCreateAnchorAsyncAction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOpenXRCreateAnchorReadyDelegate, UOpenXRSpatialAnchor*, Anchor);

	UPROPERTY(BlueprintAssignable) FOpenXRCreateAnchorReadyDelegate OnReady;
	UPROPERTY(BlueprintAssignable) FOpenXRCreateAnchorReadyDelegate OnFailed;

	UFUNCTION(BlueprintCallable, Category = "OpenXR|Spatial Entities", meta = (
		BlueprintInternalUseOnly = "true",
		WorldContext = "WorldContextObject",
		DisplayName = "Create Spatial Anchor And Wait For Tracking"))
	static OPENXRSPATIALENTITIES_API UOpenXRCreateAnchorAsyncAction* CreateSpatialAnchorAndWaitForTracking(
		UObject* WorldContextObject, const FTransform& WorldTransform);

	virtual void Activate() override;
	virtual void SetReadyToDestroy() override;

private:
	UFUNCTION()
	void HandlePoseUpdated(FTransform WorldTransform, EOpenXRSpatialAnchorTrackingState NewState);

	/** Watchdog so a runtime that never promotes to Tracking can't hang the BP. */
	bool HandleTimeout(float DeltaTime);

	void StopWatching();

	UPROPERTY(Transient)
	TObjectPtr<UOpenXRSpatialAnchor> CreatedAnchor;

	UPROPERTY(Transient)
	FTransform InputTransform;

	TWeakObjectPtr<UObject> WorldContext;

	FTSTicker::FDelegateHandle WatchdogHandle;

	static constexpr float TrackingPromotionTimeoutSeconds = 5.0f;
};
