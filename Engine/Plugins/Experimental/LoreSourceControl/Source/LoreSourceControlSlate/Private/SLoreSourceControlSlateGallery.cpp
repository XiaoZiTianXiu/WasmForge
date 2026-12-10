// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SLoreSourceControlSlateGallery.h"
#include "SLoreSourceControlConflictResolution.h"
#include "LoreSourceControlConflictResolution.h"
#include "LoreSourceControlBranchHistory.h"
#include "SLoreSourceControlBranchHistory.h"
#include "LoreSourceControlBranchExplorer.h"
#include "SLoreSourceControlBranchExplorer.h"
#include "SSourceControlControls.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SNullWidget.h"

#if !UE_BUILD_SHIPPING

#define LOCTEXT_NAMESPACE "LoreSourceControlSlateGallery"

class SLoreSourceControlSlateGallery
	: public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS( SLoreSourceControlSlateGallery ) { }
	SLATE_END_ARGS()
		
public:
	/**
	 * Constructs the widget gallery.
	 *
	 * @param InArgs - Construction arguments.
	 */
	void Construct( const FArguments& InArgs )
	{
		TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout("LoreSourceControlSlateGallery")->AddArea
			(
				FTabManager::NewPrimaryArea()
				->Split
				(
					FTabManager::NewStack()
					->AddTab("BranchHistory", ETabState::OpenedTab)
					->AddTab("ConflictResolution", ETabState::OpenedTab)
					->AddTab("BranchExplorer", ETabState::OpenedTab)
					->SetForegroundTab(FName("BranchHistory"))
				)
			);

		FGlobalTabmanager::Get()->RegisterNomadTabSpawner("BranchHistory",
				FOnSpawnTab::CreateLambda( 
					[this](const FSpawnTabArgs&) -> TSharedRef<SDockTab>
					{
						return SNew(SDockTab)
						.TabRole(ETabRole::PanelTab)
						.ContentPadding(0.0f)
						 [
							ConstructBranchHistoryWidget()
						];
					}
				)
			)
			.SetDisplayName(LOCTEXT("BranchHistoryTitle", "Branch History"))
			.SetTooltipText(LOCTEXT("BranchHistoryTooltipText", "Open the Branch History tab."));

		FGlobalTabmanager::Get()->RegisterNomadTabSpawner("ConflictResolution",
				FOnSpawnTab::CreateLambda( 
					[this](const FSpawnTabArgs&) -> TSharedRef<SDockTab>
					{
						return SNew(SDockTab)
						.TabRole(ETabRole::PanelTab)
						.ContentPadding(0.0f)
						[
							ConstructConflictResolutionWidget()
						];
					}
				)
			)
			.SetDisplayName(LOCTEXT("ConflictResolutionTitle", "Conflict Resolution"))
			.SetTooltipText(LOCTEXT("ConflictResolutionTooltipText", "Open the Conflict Resolution tab."));

		FGlobalTabmanager::Get()->RegisterNomadTabSpawner("BranchExplorer",
				FOnSpawnTab::CreateLambda(
					[this](const FSpawnTabArgs&) -> TSharedRef<SDockTab>
					{
						return SNew(SDockTab)
						.TabRole(ETabRole::PanelTab)
						.ContentPadding(0.0f)
						[
							ConstructBranchExplorerWidget()
						];
					}
				)
			)
			.SetDisplayName(LOCTEXT("BranchExplorerTitle", "Branch Explorer"))
			.SetTooltipText(LOCTEXT("BranchExplorerTooltipText", "Open the Branch Explorer tab."));

		ChildSlot
		[
			FGlobalTabmanager::Get()->RestoreFrom(Layout, TSharedPtr<SWindow>()).ToSharedRef()
		];
	};

	TSharedRef<SWidget> ConstructConflictResolutionWidget()
	{
		return MakeLoreSourceControlConflictResolution(
			LoreSourceControlConflictResolutionDummyController::Get()
		);
	};
	
	TSharedRef<SWidget> ConstructBranchHistoryWidget()
	{
		// Bind SSourceControlControls to the branch history dummy controller, which has a static lifetime.
		TSharedPtr<ILoreSourceControlBranchHistoryController> Controller = LoreSourceControlBranchHistoryDummyController::Get();
		if (Controller.IsValid())
		{
			SSourceControlControls::SetIsSyncLatestEnabled(
				FIsEnabled::CreateLambda(
					[Controller]()
					{
						return Controller->IsSyncLatestAllowed();
					}
				)
			);
			SSourceControlControls::SetIsCheckInChangesEnabled(
				FIsEnabled::CreateLambda(
					[Controller]()
					{
						return Controller->IsCheckInChangesAllowed() && !Controller->IsRewound();
					}
				)
			);
			SSourceControlControls::SetIsRestoreAsLatestEnabled(
				FIsEnabled::CreateLambda(
					[Controller]()
					{
						return Controller->IsRestoreAsLatestAllowed() && Controller->IsRewound();
					}
				)
			);

			SSourceControlControls::SetIsSyncLatestVisible(
				FIsVisible::CreateLambda(
					[Controller]()
					{
						return true;
					}
				)
			);
			SSourceControlControls::SetIsCheckInChangesVisible(
				FIsVisible::CreateLambda(
					[Controller]()
					{
						return true;
					}
				)
			);

			SSourceControlControls::SetOnSyncLatestClicked(
				FOnClicked::CreateLambda(
					[Controller]()
					{
						return Controller->SyncLatest();
					}
				)
			);
			SSourceControlControls::SetOnCheckInChangesClicked(
				FOnClicked::CreateLambda(
					[Controller]()
					{
						return Controller->CheckInChanges();
					}
				)
			);
		}

		return MakeLoreSourceControlBranchHistory(
			Controller
		);
	};

	TSharedRef<SWidget> ConstructBranchExplorerWidget()
	{
		return MakeLoreSourceControlBranchExplorer(
			LoreSourceControlBranchExplorerDummyController::Get()
		);
	};


}; // class SLoreSourceControlSlateGallery

	
/**
 * Creates a new widget gallery.
 *
 * @return The new gallery widget.
 */
TSharedRef<SWidget> MakeLoreSourceControlSlateGallery()
{
	return SNew(SLoreSourceControlSlateGallery);
};

#undef LOCTEXT_NAMESPACE

#endif // #if !UE_BUILD_SHIPPING
