// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ContentBrowserMenuContexts.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "MediaSource.h"
#include "Modules/ModuleInterface.h"
#include "TmvMediaEditorLog.h"
#include "TmvMediaEditorStyle.h"
#include "ToolMenus.h"
#include "Transcoder/TmvMediaTranscodeList.h"
#include "UObject/NameTypes.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/STmvMediaTranscoder.h"
#include "Widgets/TmvMediaEditorTranscodeUtils.h"
#include "Widgets/TmvMediaTextureViewer/STmvMediaTextureViewer.h"
#include "Widgets/TmvMediaTranscodeListCommands.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

#define LOCTEXT_NAMESPACE "TmvMediaEditorModule"

DEFINE_LOG_CATEGORY(LogTmvMediaEditor);

/**
 * Implements the TmvMediaEditor module.
 */
class FTmvMediaEditorModule	: public IModuleInterface
{
public:
	//~ Begin IModuleInterface
	virtual void StartupModule() override
	{
		RegisterTabSpawners();
		FTmvMediaTranscodeListCommands::Register();
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FTmvMediaEditorModule::ExtendContentBrowserMenus));
	}

	virtual void ShutdownModule() override
	{
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
		UnregisterTabSpawners();
		FTmvMediaTranscodeListCommands::Unregister();
	}
	//~ End IModuleInterface

protected:
	void RegisterTabSpawners()
	{
		// Editor modules may load in commandlets/headless contexts where Slate isn't initialized.
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}

		// Register the TMV Transcoder tab under the shared Media group.
		const IWorkspaceMenuStructure& MenuStructure = WorkspaceMenu::GetMenuStructure();
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TmvMediaTranscoderTabName,
			FOnSpawnTab::CreateStatic(&FTmvMediaEditorModule::SpawnTmvTranscoderTab))
			.SetGroup(MenuStructure.GetLevelEditorMediaCategory())
			.SetDisplayName(LOCTEXT("TmvMediaTranscoderTabTitle_v2", "TMV Transcoder"))
			.SetTooltipText(LOCTEXT("TmvMediaTranscoderTooltipText_v2", "Open the TMV Transcoder tab."))
			.SetIcon(FSlateIcon(FTmvMediaEditorStyle::Get().GetStyleSetName(), "TmvMediaEditor.TranscoderTabIcon"));

		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(STmvMediaTextureViewer::TabId,
			FOnSpawnTab::CreateStatic(&FTmvMediaEditorModule::SpawnTmvTextureViewerTab))
			.SetGroup(MenuStructure.GetDeveloperToolsDebugCategory())
			.SetDisplayName(LOCTEXT("TmvMediaTextureViewerTabTitle", "TMV Media Texture Viewer"))
			.SetTooltipText(LOCTEXT("TmvMediaTextureViewerTooltipText", "Open the TMV Media Texture Viewer tab to inspect a media texture's mips and the tile residency of the TMV mip buffers."))
			.SetIcon(FSlateIcon(FTmvMediaEditorStyle::Get().GetStyleSetName(), "TmvMediaEditor.TranscoderTabIcon"));
	}

	void UnregisterTabSpawners()
	{
		if (FSlateApplication::IsInitialized())
		{
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TmvMediaTranscoderTabName);
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(STmvMediaTextureViewer::TabId);
		}
	}

	static TSharedRef<SDockTab> SpawnTmvTranscoderTab(const FSpawnTabArgs& SpawnTabArgs)
	{
		// Create tab.
		TSharedPtr< STmvMediaTranscoder> TmvTranscoder;
		TSharedRef <SDockTab> Tab = SNew(SDockTab)
			.TabRole(ETabRole::NomadTab)
			[
				SAssignNew(TmvTranscoder, STmvMediaTranscoder)
			];

		return Tab;
	}

	static TSharedRef<SDockTab> SpawnTmvTextureViewerTab(const FSpawnTabArgs& SpawnTabArgs)
	{
		return SNew(SDockTab)
			.TabRole(ETabRole::NomadTab)
			[
				SNew(STmvMediaTextureViewer)
			];
	}

	/** Adds "Transcode to EXR" and "Transcode to TMV" to the media source context menus: each adds a job to the TMV Transcoder. */
	void ExtendContentBrowserMenus()
	{
		FToolMenuOwnerScoped OwnerScoped(this);
		for (const FName MenuName : { FName("ContentBrowser.AssetContextMenu.ImgMediaSource"), FName("ContentBrowser.AssetContextMenu.FileMediaSource") })
		{
			UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(MenuName);
			Menu->AddDynamicSection("TmvMediaTranscode", FNewToolMenuDelegate::CreateLambda([](UToolMenu* InToolMenu)
			{
				const UContentBrowserAssetContextMenuContext* Context = UContentBrowserAssetContextMenuContext::FindContextWithAssets(*InToolMenu);
				if (!Context || Context->SelectedAssets.Num() != 1)
				{
					return;
				}

				using UE::TmvMediaEditor::Transcode::EMediaSourceTranscodeOutput;
				const FAssetData AssetData = Context->SelectedAssets[0];
				auto MakeAction = [AssetData](EMediaSourceTranscodeOutput InOutput)
				{
					return FToolMenuExecuteAction::CreateLambda([AssetData, InOutput](const FToolMenuContext&)
					{
						if (const UMediaSource* MediaSource = Cast<UMediaSource>(AssetData.GetAsset()))
						{
							OpenTmvTranscoderTab();
							UE::TmvMediaEditor::Transcode::OnNewJobRequested().Broadcast([MediaSource, InOutput](FTmvMediaTranscodeListItem& InJob, const UTmvMediaTranscodeList& InJobList)
							{
								UE::TmvMediaEditor::Transcode::SetupMediaSourceJob(InJob, *MediaSource, InOutput, &InJobList);
							});
						}
					});
				};

				const FSlateIcon Icon(FTmvMediaEditorStyle::Get().GetStyleSetName(), "TmvMediaEditor.TranscoderTabIcon");
				FToolMenuSection& Section = InToolMenu->FindOrAddSection("TmvMediaTranscode", LOCTEXT("TranscodeSectionLabel", "Transcode"));
				Section.AddMenuEntry("TmvMedia_TranscodeToExr",
					LOCTEXT("TranscodeToExr", "Transcode to EXR"),
					LOCTEXT("TranscodeToExr_Tooltip", "Open the TMV Transcoder with a new job that writes this media as an EXR image sequence, tiled with mips."),
					Icon, MakeAction(EMediaSourceTranscodeOutput::Exr));
				Section.AddMenuEntry("TmvMedia_TranscodeToTmv",
					LOCTEXT("TranscodeToTmv", "Transcode to TMV"),
					LOCTEXT("TranscodeToTmv_Tooltip", "Open the TMV Transcoder with a new job that writes this media as a TMV video file."),
					Icon, MakeAction(EMediaSourceTranscodeOutput::Tmv));
			}));
		}
	}

	/**
	 * Call this to open the TMV Transcoder tab.
	 */
	static void OpenTmvTranscoderTab()
	{
		FTabId TabID(TmvMediaTranscoderTabName);
		FGlobalTabmanager::Get()->TryInvokeTab(TabID);
	}

private:
	/** Names for tabs. */
	static FLazyName TmvMediaTranscoderTabName;

};

FLazyName FTmvMediaEditorModule::TmvMediaTranscoderTabName(TEXT("TmvMediaTranscoder"));

IMPLEMENT_MODULE(FTmvMediaEditorModule, TmvMediaEditor);

#undef LOCTEXT_NAMESPACE
