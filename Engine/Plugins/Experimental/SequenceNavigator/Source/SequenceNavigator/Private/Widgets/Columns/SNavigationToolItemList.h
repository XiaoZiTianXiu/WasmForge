// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NavigationToolDefines.h"
#include "Widgets/SCompoundWidget.h"

class SScrollBox;

namespace UE::SequenceNavigator
{

class INavigationToolView;
class SNavigationToolTreeRow;

/** Widget that visualizes the list of children an Item has when collapsed */
class SNavigationToolItemList : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNavigationToolItemList) {}
	SLATE_END_ARGS()

	virtual ~SNavigationToolItemList() override;

	void Construct(const FArguments& InArgs
		, const FNavigationToolViewModelPtr& InItem
		, const TSharedRef<INavigationToolView>& InView
		, const TSharedRef<SNavigationToolTreeRow>& InRowWidget);

	void OnItemExpansionChanged(const TSharedPtr<INavigationToolView>& InToolView, bool bInIsExpanded);

	void Refresh();

	FReply OnItemChipSelected(const FNavigationToolViewModelPtr& InItem, const FPointerEvent& InPointerEvent);

	FReply OnItemChipValidDragOver(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent);

protected:
	FNavigationToolViewModelWeakPtr WeakItem;

	TWeakPtr<INavigationToolView> WeakView;

	TWeakPtr<SNavigationToolTreeRow> WeakRowWidget;

	TArray<FNavigationToolViewModelWeakPtr> WeakChildItems;

	TSharedPtr<SScrollBox> ItemListBox;
};

} // namespace UE::SequenceNavigator
