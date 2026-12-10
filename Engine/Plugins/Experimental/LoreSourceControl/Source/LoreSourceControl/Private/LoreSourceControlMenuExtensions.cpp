// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlMenuExtensions.h"
#include "LoreSourceControlModule.h"
#include "LoreSourceControlState.h"
#include "LoreSourceControlUtils.h"
#include "ILoreSourceControlBranchHistoryController.h"
#include "ISourceControlModule.h"
#include "ISourceControlRevision.h"
#include "SourceControlWindows.h"
#include "SourceControlHelpers.h"
#include "SourceControlProviders.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "ToolMenus.h"
#include "Misc/PackageName.h"
#include "PackageTools.h"
#include "GameFramework/Actor.h"
#include "Engine/World.h"
#include "Settings/EditorLoadingSavingSettings.h"
#include "UObject/Package.h"
#include "UObject/Linker.h"

FLoreSourceControlMenuExtensions::FLoreSourceControlMenuExtensions()
{
}

FLoreSourceControlMenuExtensions::~FLoreSourceControlMenuExtensions()
{
}

void FLoreSourceControlMenuExtensions::RegisterMenuExtensions()
{
	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FLoreSourceControlMenuExtensions::AddMenuExtensions));
	RegisterProviderChangedHandler();
}

void FLoreSourceControlMenuExtensions::UnregisterMenuExtensions()
{	
	UnregisterProviderChangedHandler();
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);
}

void FLoreSourceControlMenuExtensions::RegisterProviderChangedHandler()
{
	SourceControlProviderChangedHandle = ISourceControlModule::Get().RegisterProviderChanged(
		FSourceControlProviderChanged::FDelegate::CreateRaw(this, &FLoreSourceControlMenuExtensions::OnSourceControlProviderChanged)
	);
}

void FLoreSourceControlMenuExtensions::UnregisterProviderChangedHandler()
{
	ISourceControlModule::Get().UnregisterProviderChanged(SourceControlProviderChangedHandle);
	SourceControlProviderChangedHandle.Reset();
}

void FLoreSourceControlMenuExtensions::OnSourceControlProviderChanged(ISourceControlProvider& OldProvider, ISourceControlProvider& NewProvider)
{
	//const bool bRegisterMenuExtensions = ISourceControlModule::Get().GetProvider().GetName() == GetLoreProviderName();
	const TCHAR* LoreProviderName = SourceControlProviders::GetLoreProviderName();
	const bool bRegisterMenuExtensions = NewProvider.GetName() == LoreProviderName && OldProvider.GetName() != LoreProviderName;
	const bool bUnregisterMenuExtensions = NewProvider.GetName() != LoreProviderName && OldProvider.GetName() == LoreProviderName;

	if (bRegisterMenuExtensions)
	{
		// Switched to Lore Source Control Provider: Register Lore-specific Menu extensions
		AddMenuExtensions();
	}
	else if (bUnregisterMenuExtensions)
	{
		// Switched to a different Source Control Provider: Unregister Lore-specific Menu extensions
		RemoveMenuExtensions();
	}
}

void FLoreSourceControlMenuExtensions::AddMenuExtensions()
{
	FToolMenuOwnerScoped OwnerScoped(this);

	if (ISourceControlModule::Get().GetProvider().GetName() != SourceControlProviders::GetLoreProviderName())
	{
		// If the currently selected source control provider in not Lore, do nothing
		return;
	}

	TArray<FName> MenusToExtend;
	MenusToExtend.Add(SourceControlHistoryContextMenuName);
	MenusToExtend.Add(SourceControlBranchHistoryContextMenuName);

	for (const FName& MenuName : MenusToExtend)
	{
		// Extend the Source Control History Context Menu
		if (UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(MenuName))
		{
			FToolMenuSection& Section = Menu->FindOrAddSection("LoreGetRevision");

			Section.AddDynamicEntry("GetRevision", FNewToolMenuSectionDelegate::CreateLambda(
				[this](FToolMenuSection& InSection)
				{
					FString FileName;
					FString Revision;
					if (FindItem(InSection, FileName, Revision))
					{
						bool bAllowed = true;

						// If auto checkout is enabled and the file cannot be checked out, disallow the action.
						const UEditorLoadingSavingSettings* Settings = GetDefault<UEditorLoadingSavingSettings>();
						if (Settings->GetAutomaticallyCheckoutOnAssetModification())
						{
							const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(FileName);
							if (!RepositoryRoot.IsEmpty())
							{
								bAllowed = FLoreSourceControlModule::Get().GetCheckoutStatusCache().CanCheckout(RepositoryRoot, TArray<FString>{ FileName });
							}
						}

						// If currently in a conflict situation, disallow the action.
						if (FLoreSourceControlModule::Get().GetProvider().GetNumConflictsRemaining() > 0)
						{
							bAllowed = false;
						}

						// Always add menu entry, possibly disabled.
						InSection.AddMenuEntry("GetRevision",
							NSLOCTEXT("SourceControl.HistoryWindow.Menu", "GetRevision", "Sync this revision"),
							NSLOCTEXT("SourceControl.HistoryWindow.Menu", "GetRevisionTooltip", "Sync this revision of this asset only."),
							FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.Actions.Sync"),
							FUIAction(
								FExecuteAction::CreateLambda(
									[FileName, Revision]()
									{
										SyncSingleFile(FileName, Revision);
									}
								),
								FCanExecuteAction::CreateLambda(
									[bAllowed]()
									{
										return bAllowed;
									}
								)
							)
						);
					}
				})
			);
		}
	}
}

void FLoreSourceControlMenuExtensions::RemoveMenuExtensions()
{
	if (ISourceControlModule::Get().GetProvider().GetName() == SourceControlProviders::GetLoreProviderName())
	{
		// If the currently selected source control provider in Lore, do nothing
		return;
	}

	TArray<FName> MenusToExtend;
	MenusToExtend.Add(SourceControlHistoryContextMenuName);
	MenusToExtend.Add(SourceControlBranchHistoryContextMenuName);

	for (const FName& MenuName : MenusToExtend)
	{
		if (UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(MenuName))
		{
			Menu->RemoveSection("LoreGetRevision");
		}
	}
}

bool FLoreSourceControlMenuExtensions::FindItem(FToolMenuSection& InSection, FString& FileName, FString& Revision)
{
	if (USourceControlHistoryWidgetContext* Context = InSection.FindContext<USourceControlHistoryWidgetContext>())
	{
		if (Context->GetSelectedItems().Num() == 1)
		{
			USourceControlHistoryWidgetContext::SelectedItem SelectedItem = Context->GetSelectedItems()[0];
			FileName = SelectedItem.FileName;
			Revision = SelectedItem.Revision;
			return !FileName.IsEmpty() && !Revision.IsEmpty();
		}
	}

	if (USourceControlBranchHistoryWidgetContext* Context = InSection.FindContext<USourceControlBranchHistoryWidgetContext>())
	{
		FileName = Context->Item.FileName;
		Revision = Context->Item.RevisionNumber;
		return !FileName.IsEmpty() && !Revision.IsEmpty();
	}

	return false;
}

void FLoreSourceControlMenuExtensions::SyncSingleFile(const FString& FileName, const FString& Revision)
{
	ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();

	// Update the source control state.
	FSourceControlStatePtr State = SourceControlProvider.GetState(FileName, EStateCacheUsage::Use);
	if (!State.IsValid() || !State->GetHistorySize())
	{
		// Update the source control state WITH history information if not.
		TSharedRef<FUpdateStatus, ESPMode::ThreadSafe> UpdateOperation = ISourceControlOperation::Create<FUpdateStatus>();
		UpdateOperation->SetUpdateHistory(true);
		SourceControlProvider.Execute(UpdateOperation, FileName);

		State = SourceControlProvider.GetState(FileName, EStateCacheUsage::Use);
	}
	if (!State.IsValid())
	{
		return;
	}

	// Try to check out the file if it's unmodified at the current state if auto check out is enabled. If check out is not allowed, abort.
	// Try to avoid leaving the file with a lingering lock, so don't check out unless it exists currently.
	const UEditorLoadingSavingSettings* Settings = GetDefault<UEditorLoadingSavingSettings>();
	if (Settings->GetAutomaticallyCheckoutOnAssetModification())
	{
		if (State.IsValid() && State->IsSourceControlled() && SourceControlProvider.UsesCheckout())
		{
			TSharedRef<FCheckOut> CheckoutOperation = ISourceControlOperation::Create<FCheckOut>();
			if (SourceControlProvider.Execute(CheckoutOperation, FileName) != ECommandResult::Succeeded)
			{
				return;
			}
		}
	}

	if (FPackageName::IsPackageFilename(FileName))
	{
		// Sync the single asset file and reload the world if needed.
		auto SyncSingleFileOperation =
			[Revision](const TArray<FString>& InFileNames) -> bool
			{
				ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();

				// Must be a single file.
				const FString& FileName = InFileNames[0];

				// Get the source control state.
				FSourceControlStatePtr State = SourceControlProvider.GetState(FileName, EStateCacheUsage::Use);
				if (!State.IsValid())
				{
					return false;
				}

				// Now download the source control revision.
				TSharedPtr<ISourceControlRevision> FoundRevision = State->FindHistoryRevision(Revision);
				if (!FoundRevision.IsValid())
				{
					return false;
				}
				FString OutFileName = FileName;
				if (!FoundRevision->Get(OutFileName))
				{
					return false;
				}

				// Now make sure the AssetRegistry picks up the change in case it went from existing to non-existing or vice versa.
				FString PackageName;
				if (FPackageName::TryConvertFilenameToLongPackageName(FileName, PackageName))
				{
					if (FAssetRegistryModule* AssetRegistryModule = FModuleManager::GetModulePtr<FAssetRegistryModule>(TEXT("AssetRegistry")))
					{
						AssetRegistryModule->Get().ScanModifiedAssetFiles(TArray<FString>{ FileName });
					}
				}

				return true;
			};

		SourceControlHelpers::ApplyOperationAndReloadPackages(TArray<FString>{ FileName }, SyncSingleFileOperation, true);
	}
	else
	{
		// Sync the single file.
		TSharedPtr<ISourceControlRevision> FoundRevision = State->FindHistoryRevision(Revision);
		if (FoundRevision.IsValid())
		{
			FString OutFileName = FileName;
			if (!FoundRevision->Get(OutFileName))
			{
				return;
			}
		}
	}
}