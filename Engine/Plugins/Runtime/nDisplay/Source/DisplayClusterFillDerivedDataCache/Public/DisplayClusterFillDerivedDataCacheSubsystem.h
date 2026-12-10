// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Ticker.h"
#include "EditorSubsystem.h"
#include "UObject/ObjectPtr.h"

#include "DisplayClusterFillDerivedDataCacheSubsystem.generated.h"

#define UE_API DISPLAYCLUSTERFILLDERIVEDDATACACHE_API

class UAsyncFunctionResultVoid;

/**
 * Script API for "Build > Fill Derived Data Cache (Prepare all Shaders)": runs the DerivedDataCache commandlet in a child
 * process to compile shaders and preprocess heavy data for every asset of the project ahead of time.
 *
 * Platforms are ini platform names such as "Windows" or "Linux". Only one fill runs at a time, whether it was started
 * here or from the Build menu.
 */
UCLASS(MinimalAPI)
class UDisplayClusterFillDerivedDataCacheSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/** Target platforms the project supports (Project Settings > Supported Platforms; every known platform when none is
	 *  checked), the default for FillDerivedDataCache. */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FString> GetFillDerivedDataCachePlatforms();

	/** Fills the derived data cache for Platforms (empty = GetFillDerivedDataCachePlatforms), in a child commandlet with a
	 *  progress notification. Takes minutes to hours. Completes when the commandlet exits.
	 *  Errors (through the result): a platform the project doesn't support, a fill already running, the commandlet failing
	 *  to start, exiting with a non-zero code, or being cancelled (by CancelFillDerivedDataCache, the notification's
	 *  Cancel button, or cancelling the call that returned the result). */
	UFUNCTION(meta = (PythonCallable))
	UE_API UAsyncFunctionResultVoid* FillDerivedDataCache(const TArray<FString>& Platforms);

	/** Whether a fill is running, including one started from the Build menu. */
	UFUNCTION(meta = (PythonCallable))
	UE_API bool IsFillDerivedDataCacheRunning();

	/** Kills the running fill's commandlet and its child processes. Its result completes with an error.
	 *  Raises if no fill is running. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void CancelFillDerivedDataCache();

	//~ Begin USubsystem
	UE_API virtual void Deinitialize() override;
	//~ End USubsystem

private:
	/** Completes PendingResult when the commandlet exits */
	void OnFillCompleted(int32 ReturnCode, bool bWasCancelled);

	/** Cancels the fill when the dispatcher of FillDerivedDataCache cancels the call */
	bool TickCancellationWatch(float DeltaTime);

	void StopCancellationWatch();

	/** The result of the fill started by FillDerivedDataCache, until it completes */
	UPROPERTY(Transient)
	TObjectPtr<UAsyncFunctionResultVoid> PendingResult;

	FTSTicker::FDelegateHandle CancellationWatchHandle;
};

#undef UE_API
