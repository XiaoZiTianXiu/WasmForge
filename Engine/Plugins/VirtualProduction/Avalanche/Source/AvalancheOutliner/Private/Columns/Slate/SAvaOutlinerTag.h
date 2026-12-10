// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaOutlinerDefines.h"
#include "Widgets/SCompoundWidget.h"

class SAvaOutlinerTreeRow;

class SAvaOutlinerTag : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAvaOutlinerTag) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs
		, const FAvaOutlinerItemPtr& InItem
		, const TSharedRef<SAvaOutlinerTreeRow>& InRow);

	FText GetText() const;

private:
	TWeakPtr<IAvaOutlinerItem> Item;
};
