// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetData.h"
#include "ContentBrowserMenuContexts.h"
#include "Editor.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "FileMediaSource.h"
#include "Framework/Docking/TabManager.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "ToolMenu.h"
#include "ToolMenus.h"
#include "Transcoder/TmvMediaTranscodeList.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Docking/SDockTab.h"

namespace UE::TmvMediaEditor::Tests
{
	/** Generates the Content Browser context menu of the given media source asset. */
	static UToolMenu* GenerateAssetContextMenu(const FName InMenuName, UObject* InAsset)
	{
		UContentBrowserAssetContextMenuContext* Context = NewObject<UContentBrowserAssetContextMenuContext>();
		Context->SelectedAssets.Add(FAssetData(InAsset));
		return UToolMenus::Get()->GenerateMenu(InMenuName, FToolMenuContext(Context));
	}

	/** Counts the log lines that contain a text. */
	class FLogCounter : public FOutputDevice
	{
	public:
		explicit FLogCounter(const TCHAR* InText)
			: Text(InText)
		{
		}

		virtual void Serialize(const TCHAR* InData, ELogVerbosity::Type InVerbosity, const FName& InCategory) override
		{
			if (FCString::Strstr(InData, Text))
			{
				++Count;
			}
		}

		std::atomic<int32> Count = 0;

	private:
		const TCHAR* Text;
	};

	/** Index of the job named InName in a TMV Transcoder job list, with the list, or INDEX_NONE. */
	static int32 FindTranscoderJob(const FString& InName, UTmvMediaTranscodeList*& OutList)
	{
		for (TObjectIterator<UTmvMediaTranscodeList> It; It; ++It)
		{
			for (int32 ItemIndex = 0; ItemIndex < It->GetNumItems(); ++ItemIndex)
			{
				if (It->GetItem(ItemIndex).Name == InName)
				{
					OutList = *It;
					return ItemIndex;
				}
			}
		}
		OutList = nullptr;
		return INDEX_NONE;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTmvMediaEditorMediaSourceMenuTest, "System.Plugins.TmvMedia.MediaSourceMenu", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTmvMediaEditorMediaSourceMenuTest::RunTest(const FString& Parameters)
{
	using namespace UE::TmvMediaEditor::Tests;

	// Both media source menus have the two entries.
	const FName AssetName = MakeUniqueObjectName(GetTransientPackage(), UFileMediaSource::StaticClass(), TEXT("MS_MenuTest"));
	const FString ExrJobName = AssetName.ToString() + TEXT("_EXR");
	const FString SecondExrJobName = ExrJobName + TEXT("_2");
	UFileMediaSource* FileMediaSource = NewObject<UFileMediaSource>(GetTransientPackage(), AssetName);
	FileMediaSource->SetFilePath(FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("TmvMediaMenuTest"), TEXT("Clip.mp4")));
	TArray<TPair<FName, UObject*>> Menus = { { FName("ContentBrowser.AssetContextMenu.FileMediaSource"), FileMediaSource } };
	if (const UClass* ImgMediaSourceClass = FindObject<UClass>(nullptr, TEXT("/Script/ImgMedia.ImgMediaSource")))
	{
		Menus.Emplace(FName("ContentBrowser.AssetContextMenu.ImgMediaSource"), NewObject<UObject>(GetTransientPackage(), ImgMediaSourceClass));
	}
	else
	{
		AddWarning(TEXT("The Img Media plugin is not loaded: Img Media Source menu not tested."));
	}

	FToolMenuEntry* TranscodeToExrEntry = nullptr;
	FToolMenuContext FileMediaSourceMenuContext;
	for (const TPair<FName, UObject*>& Menu : Menus)
	{
		UToolMenu* GeneratedMenu = GenerateAssetContextMenu(Menu.Key, Menu.Value);
		FToolMenuSection* Section = GeneratedMenu ? GeneratedMenu->FindSection("TmvMediaTranscode") : nullptr;
		if (!Section)
		{
			AddError(FString::Printf(TEXT("%s has no Transcode section."), *Menu.Key.ToString()));
			continue;
		}
		FToolMenuEntry* ExrEntry = Section->FindEntry("TmvMedia_TranscodeToExr");
		TestTrue(FString::Printf(TEXT("%s has Transcode to EXR"), *Menu.Key.ToString()), ExrEntry != nullptr);
		TestTrue(FString::Printf(TEXT("%s has Transcode to TMV"), *Menu.Key.ToString()), Section->FindEntry("TmvMedia_TranscodeToTmv") != nullptr);
		if (Menu.Value == FileMediaSource)
		{
			TranscodeToExrEntry = ExrEntry;
			FileMediaSourceMenuContext = GeneratedMenu->Context;
		}
	}

	if (!TranscodeToExrEntry)
	{
		return false;
	}

	// Choosing the entry twice opens the TMV Transcoder with two jobs, the second one named apart.
	const FTabId TranscoderTabId(TEXT("TmvMediaTranscoder"));
	const bool bTabWasOpen = FGlobalTabmanager::Get()->FindExistingLiveTab(TranscoderTabId).IsValid();
	ON_SCOPE_EXIT
	{
		for (const FString& JobName : { SecondExrJobName, ExrJobName })
		{
			UTmvMediaTranscodeList* JobList = nullptr;
			const int32 JobIndex = FindTranscoderJob(JobName, JobList);
			if (JobList)
			{
				JobList->RemoveItemAt(JobIndex);
			}
		}
		if (!bTabWasOpen)
		{
			if (const TSharedPtr<SDockTab> TranscoderTab = FGlobalTabmanager::Get()->FindExistingLiveTab(TranscoderTabId))
			{
				TranscoderTab->RequestCloseTab();
			}
		}
	};

	FLogCounter CancelledTransactions(TEXT("Canceling transaction partially"));
	GLog->AddOutputDevice(&CancelledTransactions);
	TestTrue(TEXT("Transcode to EXR runs"), TranscodeToExrEntry->TryExecuteToolUIAction(FileMediaSourceMenuContext));
	TestTrue(TEXT("Transcode to EXR runs again"), TranscodeToExrEntry->TryExecuteToolUIAction(FileMediaSourceMenuContext));
	GLog->RemoveOutputDevice(&CancelledTransactions);
	TestEqual(TEXT("Adding the job keeps its undo transaction"), CancelledTransactions.Count.load(), 0);

	TestTrue(TEXT("The TMV Transcoder is open"), FGlobalTabmanager::Get()->FindExistingLiveTab(TranscoderTabId).IsValid());
	UTmvMediaTranscodeList* FirstJobList = nullptr;
	UTmvMediaTranscodeList* SecondJobList = nullptr;
	const int32 FirstJobIndex = FindTranscoderJob(ExrJobName, FirstJobList);
	const int32 SecondJobIndex = FindTranscoderJob(SecondExrJobName, SecondJobList);
	TestTrue(TEXT("The first job is in the TMV Transcoder"), FirstJobIndex != INDEX_NONE);
	TestTrue(TEXT("The second job is in the TMV Transcoder, named apart"), SecondJobIndex != INDEX_NONE && SecondJobList == FirstJobList);
	if (FirstJobList && SecondJobList && FirstJobIndex != INDEX_NONE && SecondJobIndex != INDEX_NONE)
	{
		const FTmvMediaTranscodeListItem& FirstJob = FirstJobList->GetItem(FirstJobIndex);
		const FTmvMediaTranscodeListItem& SecondJob = SecondJobList->GetItem(SecondJobIndex);
		TestTrue(TEXT("The job reads the media source"), FirstJob.Settings.InputMediaSource.Get() == FileMediaSource);
		TestFalse(TEXT("The two jobs write to different folders"), FPaths::IsSamePath(FirstJob.Settings.OutputPath.Path, SecondJob.Settings.OutputPath.Path));
	}

	// Adding a job can be undone.
	if (GEditor && GEditor->UndoTransaction())
	{
		UTmvMediaTranscodeList* JobList = nullptr;
		TestTrue(TEXT("Undo removes the second job"), FindTranscoderJob(SecondExrJobName, JobList) == INDEX_NONE);
		TestTrue(TEXT("Undo keeps the first job"), FindTranscoderJob(ExrJobName, JobList) != INDEX_NONE);
	}
	else
	{
		AddError(TEXT("Adding the job left nothing to undo."));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
