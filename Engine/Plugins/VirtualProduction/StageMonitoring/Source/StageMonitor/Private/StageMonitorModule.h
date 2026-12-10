// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IStageMonitorModule.h"


class FAutoConsoleCommand;
class FStageMonitor;
class FStageMonitorSessionManager;

DECLARE_LOG_CATEGORY_EXTERN(LogStageMonitor, Log, All);


class FStageMonitorModule : public IStageMonitorModule
{
public:	
	virtual ~FStageMonitorModule() = default;
	
	//~ Begin IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~End IModuleInterface

	//~Begin IStageMonitorModule interface
	virtual IStageMonitor& GetStageMonitor() override;
	virtual IStageMonitorSessionManager& GetStageMonitorSessionManager() override;
	virtual void EnableMonitor(bool bEnable) override;
	//~End IStageMonitorModule interface

	/** Whether the monitor and session manager exist (they are created once the engine loop is initialized) */
	bool IsInitialized() const
	{
		return StageMonitor.IsValid() && SessionManager.IsValid();
	}

private:

	/** Create StageMonitor when engine is fully initialized */
	void OnEngineLoopInitComplete();

protected:
	
	/** Single instance of the StageMonitor */
	TUniquePtr<FStageMonitor> StageMonitor;

	/** Stage monitor session manager responsible to create/load/save sessions */
	TUniquePtr<FStageMonitorSessionManager> SessionManager;

#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
	TUniquePtr<FAutoConsoleCommand> CommandStart;
	TUniquePtr<FAutoConsoleCommand> CommandStop;
#endif
};
