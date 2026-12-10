// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Textures/SlateIcon.h"
#include "Framework/Docking/TabManager.h"

#define UE_API STATETREEEDITORMODULE_API

class SDockTab;

namespace UE::StateTreeEditor
{
	struct FMinorWorkspaceTabConfig
	{
		FName ID;
		FText Label;
		FText Tooltip;
		FSlateIcon Icon;
		FName UISystemID;
	};

	struct FSpawnedWorkspaceTab
	{
		FName TabID;
		TWeakPtr<SDockTab> DockTab;
	};

	// Interface required for re-using the same tab management across different AssetEditors
	class FWorkspaceTabHost : public TSharedFromThis<FWorkspaceTabHost>
	{
	public:
		static UE_API const FLazyName BindingTabId;
		static UE_API const FLazyName DebuggerTabId;
		static UE_API const FLazyName OutlinerTabId;
		static UE_API const FLazyName SearchTabId;
		static UE_API const FLazyName StatisticsTabId;
		static UE_API const FLazyName StateCentricViewTabId;
		static UE_API const FLazyName GraphViewTabID;
		static UE_API const FLazyName EventsTabId;

	public:
		UE_API FWorkspaceTabHost();
		virtual ~FWorkspaceTabHost() = default;

		UE_API FOnSpawnTab CreateSpawnDelegate(FName TabID);
		UE_API TConstArrayView<FMinorWorkspaceTabConfig> GetTabConfigs() const;
		UE_API void RemoveTabConfig(FName TabID);

		TConstArrayView<FSpawnedWorkspaceTab> GetSpawnedTabs() const
		{
			return SpawnedTabs;
		}

		UE_API TSharedRef<SDockTab> Spawn(FName TabID);

		DECLARE_MULTICAST_DELEGATE_OneParam(FOnWorkspaceSpawnTab, FSpawnedWorkspaceTab);
		FOnWorkspaceSpawnTab OnTabSpawned;
		FOnWorkspaceSpawnTab OnTabClosed;

	private:
		UE_API TSharedRef<SDockTab> HandleSpawnDelegate(const FSpawnTabArgs& Args, FName TabID);
		UE_API void HandleTabClosed(TSharedRef<SDockTab>);
		TArray<FSpawnedWorkspaceTab> SpawnedTabs;
		TArray<FMinorWorkspaceTabConfig> TabConfigs;
	};
}

#undef UE_API
