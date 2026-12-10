// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SequenceTree/Columns/IAvaSequenceColumn.h"

class FAvaSequenceStatusColumn : public IAvaSequenceColumn
{
public:
	UE_AVA_INHERITS(FAvaSequenceStatusColumn, IAvaSequenceColumn);

	//~ Begin IAvaSequenceColumn
	virtual FText GetColumnDisplayNameText() const override;
	virtual FText GetColumnToolTipText() const override;
	virtual SHeaderRow::FColumn::FArguments ConstructHeaderRowColumn() override;
	virtual TSharedRef<SWidget> ConstructRowWidget(const FAvaSequenceItemPtr& InItem, const TSharedPtr<SAvaSequenceItemRow>& InRow) override;
	//~ End IAvaSequenceColumn
};
