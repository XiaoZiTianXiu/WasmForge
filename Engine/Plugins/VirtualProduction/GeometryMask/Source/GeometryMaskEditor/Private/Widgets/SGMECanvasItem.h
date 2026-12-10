// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SGMEImageItem.h"
#include "Templates/SharedPointer.h"

class FGMECanvasItemViewModel;
class IGMETreeNodeViewModel;
class ITableRow;
class STableViewBase;

class SGMECanvasItem
	: public SGMEImageItem<FGMECanvasItemViewModel>
{
public:
	SLATE_BEGIN_ARGS(SGMECanvasItem) {}
	SLATE_END_ARGS()

	/** Constructs this widget with InArgs */
	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTableView, const TSharedRef<FGMECanvasItemViewModel>& InViewModel);

protected:
	FText GetLabel() const;
	virtual FOptionalSize GetAspectRatio() override;

private:
	TSharedPtr<FGMECanvasItemViewModel> ViewModel;
};
