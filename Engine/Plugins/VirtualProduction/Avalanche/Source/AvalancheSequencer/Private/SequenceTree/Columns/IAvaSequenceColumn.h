// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaSequenceItemShared.h"
#include "AvaType.h"
#include "Widgets/Views/SHeaderRow.h"

class SAvaSequenceItemRow;

class IAvaSequenceColumn : public IAvaTypeCastable, public TSharedFromThis<IAvaSequenceColumn>
{
public:
	UE_AVA_INHERITS(IAvaSequenceColumn, IAvaTypeCastable);

	FName GetColumnId() const { return GetTypeId().ToName(); }

	virtual FText GetColumnDisplayNameText() const = 0;

	virtual FText GetColumnToolTipText() const = 0;

	virtual SHeaderRow::FColumn::FArguments ConstructHeaderRowColumn() = 0;

	virtual TSharedRef<SWidget> ConstructRowWidget(const FAvaSequenceItemPtr& InItem, const TSharedPtr<SAvaSequenceItemRow>& InRow) = 0;
};
