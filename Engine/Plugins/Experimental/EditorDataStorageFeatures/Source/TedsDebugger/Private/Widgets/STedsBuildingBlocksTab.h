// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Containers/StringView.h"
#include "Containers/UnrealString.h"
#include "Framework/Commands/UICommandList.h"
#include "Internationalization/Text.h"
#include "Misc/TVariant.h"
#include "Templates/Tuple.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STreeView.h"

namespace UE::Editor::DataStorage::Debug
{
	/** A single member function of a capability (populated via X-macros). */
	struct FFunctionItem
	{
		FAnsiStringView Name;
		FAnsiStringView ReturnType;
		TArray<TPair<FAnsiStringView, FAnsiStringView>> Args;  // { TypeString, NameString } per parameter
		bool bIsConst = false;
	};

	/** A query context capability and all its member functions (populated via X-macros). */
	struct FCapabilityItem
	{
		FAnsiStringView Name;
		bool bSupportsSingle = false;
		bool bSupportsBatch = false;
		TArray<FFunctionItem> Functions;
	};

	enum class EColumnType : uint8
	{
		Column,
		Tag,
		DynamicColumn,
		DynamicTag
	};

	/** A single row in the column browser list. */
	struct FColumnBrowserItem
	{
		FText FriendlyName; // DisplayName meta, or auto-formatted from struct name
		FText Name; // "F" + Struct->GetName()
		FText FullPath; // Struct->GetPathName(), shown as tooltip on the Name cell
		FText Documentation; // Struct->GetToolTipText()
		EColumnType ColumnType;
	};

	/**
	 * Adapter node for STreeView: holds either a Capability (root nodes) or Function (child nodes).
	 * Root nodes have Capability set and Children populated; leaf nodes have Function set.
	 */
	struct FCapabilityTreeItem
	{
		TVariant<const FCapabilityItem*, const FFunctionItem*> Value;
		TArray<TSharedPtr<FCapabilityTreeItem>> Children; // populated for root nodes only
	};

	/**
	 * Tab showing the building blocks available for working with TEDS:
	 *   Top:    All query context capabilities with their member functions (tree view, expanded by default).
	 *   Bottom: All registered column and tag types (list view).
	 */
	class SBuildingBlocksTab final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SBuildingBlocksTab) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs);

	private:
		TSharedRef<ITableRow> MakeCapabilityRow(
			TSharedPtr<FCapabilityTreeItem> Item, const TSharedRef<STableViewBase>& OwnerTable);

		void OnGetChildren(
			TSharedPtr<FCapabilityTreeItem> Item,
			TArray<TSharedPtr<FCapabilityTreeItem>>& OutChildren);

		TSharedRef<ITableRow> MakeColumnRow(
			TSharedPtr<FColumnBrowserItem> Item, const TSharedRef<STableViewBase>& OwnerTable);

		TSharedPtr<SWidget> MakeCapabilityContextMenu();
		TSharedPtr<SWidget> MakeColumnContextMenu();

		FReply OnCapabilityKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent);
		FReply OnColumnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent);

		void CopySelectedCapabilityItem();
		bool CanCopySelectedCapabilityItem() const;

		void CopySelectedColumnItem();
		bool CanCopySelectedColumnItem() const;

		// Owns the capability data so that tree node pointers into it remain valid.
		TArray<FCapabilityItem> CapabilityItems;
		TArray<TSharedPtr<FCapabilityTreeItem>> RootItems;
		TSharedPtr<STreeView<TSharedPtr<FCapabilityTreeItem>>> CapabilityTreeView;
		TSharedPtr<FUICommandList> CapabilityCommandList;

		TArray<TSharedPtr<FColumnBrowserItem>> ColumnItems;
		TSharedPtr<SListView<TSharedPtr<FColumnBrowserItem>>> ColumnListView;
		TSharedPtr<FUICommandList> ColumnCommandList;
	};
}
