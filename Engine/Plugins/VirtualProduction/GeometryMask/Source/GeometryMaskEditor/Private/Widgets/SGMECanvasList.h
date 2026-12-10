// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

class FGMECanvasListViewModel;
class IGMETreeNodeViewModel;
class ITableRow;
class STableViewBase;
template <typename ItemType> class SListView;

class SGMECanvasList
	: public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SGMECanvasList)
	{ }
	SLATE_END_ARGS()

	virtual ~SGMECanvasList() override;

	/** Constructs this widget with InArgs */
	void Construct(const FArguments& InArgs, TSharedRef<FGMECanvasListViewModel> InViewModel);

private:
	TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<IGMETreeNodeViewModel> InViewModel, const TSharedRef<STableViewBase>& InOwnerTable);

	void Refresh();
	
private:
	TSharedPtr<FGMECanvasListViewModel> ViewModel;
	
	TSharedPtr<SListView<TSharedPtr<IGMETreeNodeViewModel>>> CanvasListWidget;

	TArray<TSharedPtr<IGMETreeNodeViewModel>> CanvasItems;	
};
