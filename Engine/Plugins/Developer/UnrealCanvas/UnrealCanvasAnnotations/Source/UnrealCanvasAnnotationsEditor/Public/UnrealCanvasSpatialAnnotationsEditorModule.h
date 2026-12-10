// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Containers/Ticker.h"
#include "Templates/UniquePtr.h"

class ILevelEditor;
struct IModelContextProtocolTool;
namespace UE::Toolset
{
	class FToolsetRegistration;
}

class FUnrealCanvasSpatialAnnotationsEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	void LateStartup();
	void RegisterTools();
	void RegisterToolset(bool bIsLastChance);
	void HandleLevelEditorCreated(TSharedPtr<ILevelEditor> LevelEditor);
	bool TickGather(float DeltaTime);

	TArray<TSharedRef<IModelContextProtocolTool>> RegisteredTools;
	/** Serves the editor subsystem's AICallable functions over MCP once the level editor is up. */
	TUniquePtr<UE::Toolset::FToolsetRegistration> SubsystemToolsetRegistration;
	FDelegateHandle OnEngineInitCompleteHandle;
	FDelegateHandle OnRefreshToolsHandle;
	FDelegateHandle OnLevelEditorCreatedHandle;
	/** The annotation tools work on the level editor's world and viewport, so they wait for it. */
	bool bHasLevelEditor = false;
	FDelegateHandle OnPreSaveWorldHandle;
	FDelegateHandle OnPostSaveWorldHandle;
	FDelegateHandle OnPreSaveExternalActorsHandle;
	FDelegateHandle OnPostSaveExternalActorsHandle;
	FTSTicker::FDelegateHandle GatherTickerHandle;
	double LastGatherTime = 0.0;
	bool bMcpToolsRegistered = false;
	bool bToolsetRegistered = false;
	bool bLateStartupDone = false;
	bool bDisplayAutoStarted = false;
	bool bCaptureRefHeld = false;
};
