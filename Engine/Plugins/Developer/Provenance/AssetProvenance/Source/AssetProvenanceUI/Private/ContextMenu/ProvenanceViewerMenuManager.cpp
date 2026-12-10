// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ContextMenu/ProvenanceViewerMenuManager.h"

#include "AssetRegistry/AssetData.h"
#include "ContentBrowserMenuContexts.h"
#include "Framework/Commands/UIAction.h"
#include "Internationalization/Internationalization.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"
#include "ToolMenuOwner.h"
#include "ToolMenuSection.h"
#include "ToolMenus.h"
#include "Viewer/ProvenanceViewerWindow.h"

#define LOCTEXT_NAMESPACE "ProvenanceViewerMenu"

namespace UE::AssetProvenanceUI::ProvenanceViewerMenuDetail
{
/** Identifies everything this manager adds to UToolMenus, so it can all be removed in one call. */
constexpr const TCHAR* MenuOwnerName = TEXT("ProvenanceViewerMenu");

static void PopulateProvenanceSection(UToolMenu* InMenu)
{
	const UContentBrowserAssetContextMenuContext* const Context = InMenu->FindContext<UContentBrowserAssetContextMenuContext>();
	// The viewer shows one asset's history, so a multi-selection has nothing to open.
	if (!Context || Context->SelectedAssets.Num() != 1)
	{
		return;
	}

	FToolMenuSection& Section = InMenu->FindOrAddSection(TEXT("Provenance"), LOCTEXT("Provenance", "Provenance"));
	FToolMenuEntry& ViewEntry = Section.AddMenuEntry(
		TEXT("ViewProvenance"),
		LOCTEXT("ViewProvenance", "View Provenance..."),
		LOCTEXT("ViewProvenance.Tooltip", "Shows the provenance data recorded for this asset: each version of it, what was done in each, and the provenance its ingredients carried in. Read-only."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([Asset = Context->SelectedAssets[0]]()
		{
			ProvenanceViewerWindow::Open(Asset);
		})));
	// First rather than relative to the test submenu: each dynamic section is assembled on its own and merged in
	// registration order, so an "after" anchor would only resolve if this one happened to be merged first.
	ViewEntry.InsertPosition = FToolMenuInsert(NAME_None, EToolMenuInsertType::First);
}
}

namespace UE::AssetProvenanceUI
{
FProvenanceViewerMenuManager::FProvenanceViewerMenuManager()
{
	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FProvenanceViewerMenuManager::RegisterMenus));
}

FProvenanceViewerMenuManager::~FProvenanceViewerMenuManager()
{
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(ProvenanceViewerMenuDetail::MenuOwnerName);
}

void FProvenanceViewerMenuManager::RegisterMenus()
{
	UToolMenus* const ToolMenus = UToolMenus::Get();
	UToolMenu* const AssetContextMenu = ToolMenus ? ToolMenus->ExtendMenu(TEXT("ContentBrowser.AssetContextMenu")) : nullptr;
	if (!AssetContextMenu)
	{
		return;
	}

	const FToolMenuOwnerScoped OwnerScoped(ProvenanceViewerMenuDetail::MenuOwnerName);
	AssetContextMenu->AddDynamicSection(
		TEXT("ProvenanceViewer"),
		FNewToolMenuDelegate::CreateStatic(&ProvenanceViewerMenuDetail::PopulateProvenanceSection));
}
}

#undef LOCTEXT_NAMESPACE
