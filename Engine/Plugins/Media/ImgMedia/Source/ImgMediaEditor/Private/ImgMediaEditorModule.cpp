// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ImgMediaEditorModule.h"
#include "Modules/ModuleManager.h"

#include "Customizations/ImgMediaSourceCustomization.h"
#include "Framework/Application/SlateApplication.h"
#include "ImgMediaEditorModule.h"
#include "IImgMediaModule.h"
#include "ImgMediaSource.h"
#include "PropertyEditorModule.h"
#include "UObject/NameTypes.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SImgMediaBandwidth.h"
#include "Widgets/SImgMediaCache.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "ImgMediaEditorModule"

DEFINE_LOG_CATEGORY(LogImgMediaEditor);

static const FName ImgMediaBandwidthTabName(TEXT("ImgMediaBandwidth"));
static const FName ImgMediaCacheTabName(TEXT("ImgMediaCache"));

/**
 * Implements the ImgMediaEditor module.
 */
class FImgMediaEditorModule
	: public IImgMediaEditorModule
{
public:
	//~ IImgMediaEditorModule interface
	const TArray<TWeakPtr<FImgMediaPlayer>>& GetMediaPlayers()
	{
		return MediaPlayers;
	}

	//~ IModuleInterface interface

	virtual void StartupModule() override
	{
		RegisterCustomizations();
		RegisterTabSpawners();

		IImgMediaModule* ImgMediaModule = FModuleManager::LoadModulePtr<IImgMediaModule>("ImgMedia");
		if (ImgMediaModule != nullptr)
		{
			ImgMediaModule->OnImgMediaPlayerCreated.AddRaw(this, &FImgMediaEditorModule::OnImgMediaPlayerCreated);

		}
	}

	virtual void ShutdownModule() override
	{
		UnregisterTabSpawners();
		UnregisterCustomizations();
	}

protected:

	/** Register details view customizations. */
	void RegisterCustomizations()
	{
		CustomizedStructName = FImgMediaSourceCustomizationSequenceProxy::StaticStruct()->GetFName();

		FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		{
#if WITH_EDITORONLY_DATA
			PropertyModule.RegisterCustomPropertyTypeLayout(CustomizedStructName, FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FImgMediaSourceCustomization::MakeInstance));
#endif // WITH_EDITORONLY_DATA
		}
	}

	/** Unregister details view customizations. */
	void UnregisterCustomizations()
	{
		FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		{
#if WITH_EDITORONLY_DATA
			PropertyModule.UnregisterCustomPropertyTypeLayout(CustomizedStructName);
#endif // WITH_EDITORONLY_DATA
		}
	}

	void RegisterTabSpawners()
	{
		const IWorkspaceMenuStructure& MenuStructure = WorkspaceMenu::GetMenuStructure();
		TSharedRef<FWorkspaceItem> MediaBrowserGroup = MenuStructure.GetLevelEditorMediaCategory();

		// Add bandwidth tab.
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(ImgMediaBandwidthTabName,
			FOnSpawnTab::CreateStatic(&FImgMediaEditorModule::SpawnBandwidthTab))
			.SetGroup(MediaBrowserGroup)
			.SetDisplayName(LOCTEXT("ImgMediaBandwidthMonitorTabTitle", "Bandwidth Monitor"))
			.SetTooltipText(LOCTEXT("ImgMediaBandwidthMonitorTooltipText", "Open the bandwidth monitor tab."))
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "SequenceRecorder.TabIcon"));

		// Add cache tab.
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(ImgMediaCacheTabName,
			FOnSpawnTab::CreateStatic(&FImgMediaEditorModule::SpawnCacheTab))
			.SetGroup(MediaBrowserGroup)
			.SetDisplayName(LOCTEXT("ImgMediaGlobalCacheTabTitle", "Global Cache"))
			.SetTooltipText(LOCTEXT("ImgMediaGlobalCacheTooltipText", "Open the global cache tab."))
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "SequenceRecorder.TabIcon"));
	}

	void UnregisterTabSpawners()
	{
		if (FSlateApplication::IsInitialized())
		{
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(ImgMediaCacheTabName);
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(ImgMediaBandwidthTabName);
		}
	}

	static TSharedRef<SDockTab> SpawnBandwidthTab(const FSpawnTabArgs& SpawnTabArgs)
	{
		return SNew(SDockTab)
			.TabRole(ETabRole::NomadTab)
			[
				SNew(SImgMediaBandwidth)
			];
	}

	static TSharedRef<SDockTab> SpawnCacheTab(const FSpawnTabArgs& SpawnTabArgs)
	{
		return SNew(SDockTab)
			.TabRole(ETabRole::NomadTab)
			[
				SNew(SImgMediaCache)
			];
	}

	void OnImgMediaPlayerCreated(const TSharedPtr<FImgMediaPlayer>& Player)
	{
		// Try and replace an expired player.
		bool bIsAdded = false;
		for (TWeakPtr<FImgMediaPlayer>& PlayerPointer : MediaPlayers)
		{
			if (PlayerPointer.IsValid() == false)
			{
				PlayerPointer = Player;
				bIsAdded = true;
				break;
			}
		}

		// If we were not able to add it, just add it now.
		if (bIsAdded == false)
		{
			MediaPlayers.Add(Player);
		}

		// Send out the message.
		OnImgMediaEditorPlayersUpdated.Broadcast();
	}

private:

	/** Customization name to avoid reusing staticstruct during shutdown. */
	FName CustomizedStructName;

	/** Array of all our players. */
	TArray<TWeakPtr<FImgMediaPlayer>> MediaPlayers;
};

IMPLEMENT_MODULE(FImgMediaEditorModule, ImgMediaEditor);

#undef LOCTEXT_NAMESPACE
