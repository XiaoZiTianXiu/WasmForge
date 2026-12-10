// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "Modules/ModuleInterface.h"
#include "TrajectoryRewindDebuggerExtension.h"
#include "ToolMenus.h"
#include "Toolkits/AssetEditorToolkit.h"

#define LOCTEXT_NAMESPACE "FTrajectoryEditorModule"

class FTrajectoryToolsModule : public IModuleInterface
{
private:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	FRewindDebuggerTrajectory RewindDebuggerTrajectoryExtension;
};

void FTrajectoryToolsModule::StartupModule()
{
	if (GIsEditor && !IsRunningCommandlet())
	{
		RewindDebuggerTrajectoryExtension.Initialize();
		IModularFeatures::Get().RegisterModularFeature(IRewindDebuggerExtension::ModularFeatureName, &RewindDebuggerTrajectoryExtension);
	}
}

void FTrajectoryToolsModule::ShutdownModule()
{
	RewindDebuggerTrajectoryExtension.Shutdown();
	IModularFeatures::Get().UnregisterModularFeature(IRewindDebuggerExtension::ModularFeatureName, &RewindDebuggerTrajectoryExtension);
}

IMPLEMENT_MODULE(FTrajectoryToolsModule, TrajectoryTools)

#undef LOCTEXT_NAMESPACE
