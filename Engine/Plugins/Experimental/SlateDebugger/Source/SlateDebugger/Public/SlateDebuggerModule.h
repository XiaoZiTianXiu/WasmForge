// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "ToolsetCore/ToolsetRegistration.h"

class SDockTab;
class FSpawnTabArgs;

class FSlateDebuggerModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
private:
	void OnAllModuleLoadingPhasesComplete();
	void OnPreExit();
	TSharedRef<SDockTab> SpawnNavLoggerTab(const FSpawnTabArgs& Args);
	void RegisterTab();
	void UnregisterTab();
	TOptional<UE::Toolset::FToolsetRegistration> ToolsetRegistration;
};
