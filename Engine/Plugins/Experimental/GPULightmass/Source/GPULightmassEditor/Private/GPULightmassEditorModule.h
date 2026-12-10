// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "TickableEditorObject.h"
#include "Input/Reply.h"

class FExtender;
class FMenuBuilder;
class FSpawnTabArgs;
class FUICommandList;
class IDetailsView;
class SDockTab;
class STextBlock;

enum class EMapChangeType : uint8;

class FGPULightmassEditorModule : public IModuleInterface
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	TSharedPtr<IDetailsView> SettingsView;
	TSharedRef<SDockTab> SpawnSettingsTab(const FSpawnTabArgs& Args);	
	void UpdateSettingsTab();
	void RegisterTabSpawner();
	void OnMapChanged(UWorld* InWorld, EMapChangeType MapChangeType);

	TSharedRef<FExtender> OnExtendLevelEditorBuildMenu(const TSharedRef<FUICommandList> CommandList);
	void CreateBuildMenu(FMenuBuilder& Builder);

	static bool IsRealtimeOn();
	static bool IsRunning();
	static bool IsBakeWhatYouSeeMode();

	FReply OnStartClicked();
	FReply OnSaveAndStopClicked();
	FReply OnCancelClicked();

private:
	struct FMessage
	{
		ELogVerbosity::Type Severity;
		FText Text;
	};

	FMessage Message = {};
	TSharedPtr<STextBlock> MessageWidget;
};
