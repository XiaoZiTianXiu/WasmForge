// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Templates/UniquePtr.h"

class FDisplayClusterFillDerivedDataCacheWorker;

class FDisplayClusterFillDerivedDataCacheModule : public IModuleInterface
{
public:
	
	static FDisplayClusterFillDerivedDataCacheModule& Get();

	//~ Begin IModuleInterface Interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface Interface

	/**
	 * Starts InWorker as the one Fill Derived Data Cache run, shared by the Build menu entry and
	 * UDisplayClusterFillDerivedDataCacheSubsystem. Returns false, without starting InWorker, if a run is in progress or
	 * InWorker fails to start.
	 */
	bool StartWorker(TUniquePtr<FDisplayClusterFillDerivedDataCacheWorker> InWorker);

	/** Whether a Fill Derived Data Cache run is in progress. */
	bool IsWorkerRunning() const;

	/** Kills the running commandlet. Returns false if no run is in progress. */
	bool CancelWorker();

protected:
	
	void CreateAsyncTaskWorker();
	TUniquePtr<FDisplayClusterFillDerivedDataCacheWorker> AsyncTaskWorker;

private:
	
	void OnFEngineLoopInitComplete();
};
