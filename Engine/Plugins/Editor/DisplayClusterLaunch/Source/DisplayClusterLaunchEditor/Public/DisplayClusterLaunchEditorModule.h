// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConcertMessageData.h"
#include "IConcertModule.h"

#include "Containers/Array.h"
#include "Containers/Ticker.h"
#include "Misc/Optional.h"
#include "Modules/ModuleInterface.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/WeakObjectPtrTemplates.h"

struct FPlacementCategoryInfo;
class UDisplayClusterLaunchEditorProjectSettings;
class ADisplayClusterRootActor;
class FMenuBuilder;
class FName;
class FString;
class FText;
class FUICommandList;
class IAssetRegistry;
class ISettingsSection;
class SWidget;

struct FAssetData;
struct FProcHandle;
struct FSoftObjectPath;
struct FSlateIcon;

class FDisplayClusterLaunchEditorModule : public IModuleInterface
{
public:

	enum class EConcertServerRequestStatus
	{
		None,
		ShutdownRequested,
		LaunchRequested,
		ReuseExisting
	};

	struct FDisplayClusterLaunchMultiUserServerTrackingData
	{
		FString GeneratedMultiUserServerName;
		FConcertServerInfo MultiUserServerInfo;
		FProcHandle MultiUserServerHandle;
	};
	
	/** Callback of LaunchNodes: the launched node ids, and an error message (empty on success). */
	using FOnLaunchNodesDone = TFunction<void(TArray<FString> /*LaunchedNodeIds*/, FString /*Error*/)>;

	DISPLAYCLUSTERLAUNCHEDITOR_API static FDisplayClusterLaunchEditorModule& Get();

	//~ Begin IModuleInterface Interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface Interface
	
	static void OpenProjectSettings();

	/**
	 * Performs a sanity check to determine if nDisplay can be launched
	 * and if so, gets Concert parameters async if Concert is enabled for the launch.
	 * Ultimately, LaunchDisplayClusterProcess will be called when Concert parameters are skipped or returned.
	 */
	DISPLAYCLUSTERLAUNCHEDITOR_API void TryLaunchDisplayClusterProcess();

	/** Terminates the launched node processes, and fails a LaunchNodes request that is still waiting for Multi-User. */
	DISPLAYCLUSTERLAUNCHEDITOR_API void TerminateActiveDisplayClusterProcesses();

	/**
	 * Launches NodeIds of RootActor's config as local -game processes, without using the toolbar's selection. Empty
	 * PrimaryNodeId keeps the config's primary node if it is launched, else uses the first of NodeIds. When the project
	 * settings connect nodes to Multi-User, the Concert server and session are found or created asynchronously first.
	 * OnDone is called exactly once, on the game thread: with the launched ids once the processes have started (and,
	 * with Multi-User, once this editor has joined the session), or with an error.
	 * With bAllowDialogs false, unsaved changes to the level, the stage or its asset fail the launch instead of prompting.
	 * Returns false if the request was rejected; OnDone has then already been called with the error.
	 */
	DISPLAYCLUSTERLAUNCHEDITOR_API bool LaunchNodes(ADisplayClusterRootActor* RootActor, const TArray<FString>& NodeIds, const FString& PrimaryNodeId,
		bool bAllowDialogs, FOnLaunchNodesDone OnDone);

	/** Node ids of launched processes that are still running. */
	DISPLAYCLUSTERLAUNCHEDITOR_API TArray<FString> GetActiveProcessNodeIds();

private:
	/** A launch from the toolbar or from LaunchNodes, from TryLaunch/LaunchNodes until its processes have started or it failed. */
	struct FLaunchRequest
	{
		TWeakObjectPtr<ADisplayClusterRootActor> RootActor;
		TArray<FString> NodeIds;
		FString PrimaryNodeId;

		/** Toolbar launch: re-read the actor and nodes from the toolbar selection after the level is saved. */
		bool bUseSelection = false;
		bool bAllowDialogs = true;

		/** Null for toolbar launches. */
		FOnLaunchNodesDone OnDone;

		double StartTimeSeconds = 0.0;

		/** Set once the processes have started while the editor is still joining the Multi-User session. */
		bool bWaitingForSession = false;
		TArray<FString> LaunchedNodeIds;
	};

	/** A launched node process. */
	struct FNodeProcess
	{
		FString NodeId;
		FProcHandle Handle;
	};

	/** Starts ActiveLaunchRequest: Multi-User discovery first if enabled, else the processes. */
	void StartLaunch();

	/** Ends ActiveLaunchRequest, logs Error if any and calls its OnDone. */
	void CompleteLaunch(const FString& Error);

	/** Times out LaunchNodes requests and completes them once the Multi-User session is joined. */
	bool TickLaunchRequest(float DeltaTime);

	/** Why a launch without dialogs can't proceed (unsaved level, stage or asset), or empty. */
	FString GetUnsavedChangesError(const ADisplayClusterRootActor& RootActor) const;

	void EnsureMultiUserDiscovery();
	void StopMultiUserDiscovery();

	void OnFEngineLoopInitComplete();

	void LaunchConcertServer();

	void FindOrLaunchConcertServer();
	void OnServersAssumedReady();
	void FindAppropriateServer();
	void ConnectToSession();
	
	void LaunchDisplayClusterProcess();

	void RegisterToolbarItem();
	FText GetToolbarButtonTooltipText();
	FSlateIcon GetToolbarButtonIcon();
	void OnClickToolbarButton();
	void RemoveToolbarItem();
	
	void RegisterProjectSettings() const;

	static void RegisterPlacementModeItemsIfTheyExist();
	static const FPlacementCategoryInfo* GetDisplayClusterPlacementCategoryInfo();

	/** Returns a list of selected nodes as FText separated by new lines with the Primary Node marked. */
	FText GetSelectedNodesListText() const;

	void GetProjectSettingsArguments(
		const UDisplayClusterLaunchEditorProjectSettings* ProjectSettings, FString& ConcatenatedCommandLineArguments, 
		FString& ConcatenatedConsoleCommands, TSet<FString>& DPCvars, FString& ConcatenatedLogCommands);

	TArray<TWeakObjectPtr<ADisplayClusterRootActor>> GetAllDisplayClusterConfigsInWorld();
	bool DoesCurrentWorldHaveDisplayClusterConfig();
	void ApplyDisplayClusterConfigOverrides(class UDisplayClusterConfigurationData* ConfigDataCopy, const TArray<FString>& NodeIds, const FString& PrimaryNodeId);

	/** Updates the selected nDisplay actor if invalid or unresolvable */
	void RefreshSelectedDisplayActor();

	void SetSelectedDisplayClusterConfigActor(ADisplayClusterRootActor* SelectedActor);
	void ToggleDisplayClusterConfigActorNodeSelected(FString InNodeName);
	bool IsDisplayClusterConfigActorNodeSelected(FString InNodeName);
	void SetSelectedConsoleVariablesAsset(const FAssetData InConsoleVariablesAsset);

	void SelectFirstNode(ADisplayClusterRootActor* InConfig);
	
	TSharedRef<SWidget> CreateToolbarMenuEntries();
	void AddDisplayClusterLaunchConfigurations(
		IAssetRegistry* AssetRegistry, FMenuBuilder& MenuBuilder, TArray<TWeakObjectPtr<ADisplayClusterRootActor>>& DisplayClusterConfigs);
	void AddDisplayClusterLaunchNodes(class IAssetRegistry* AssetRegistry, FMenuBuilder& MenuBuilder);
	void AddConsoleVariablesEditorAssetsToToolbarMenu(IAssetRegistry* AssetRegistry, FMenuBuilder& MenuBuilder);
	void AddOptionsToToolbarMenu(FMenuBuilder& MenuBuilder);

	bool GetConnectToMultiUser() const;
	const FString& GetConcertServerName();
	const FString& GetConcertSessionName(); 

	void RemoveTerminatedNodeProcesses();

	bool bAreConfigsFoundInWorld = false;

	FSoftObjectPath SelectedDisplayClusterConfigActor;
	TArray<FString> SelectedDisplayClusterConfigActorNodes;
	FString SelectedDisplayClusterConfigActorPrimaryNode;
	
	FSoftObjectPath SelectedAdditionalConsoleVariablesAsset;

	FDisplayClusterLaunchMultiUserServerTrackingData ServerTrackingData;
	FString CachedConcertSessionName;
	
	TArray<FNodeProcess> ActiveDisplayClusterProcesses;

	TOptional<FLaunchRequest> ActiveLaunchRequest;
	FTSTicker::FDelegateHandle LaunchRequestTickerHandle;

	EConcertServerRequestStatus ConcertServerRequestStatus = EConcertServerRequestStatus::None;

	bool bDidStartDiscovery = false;
};
