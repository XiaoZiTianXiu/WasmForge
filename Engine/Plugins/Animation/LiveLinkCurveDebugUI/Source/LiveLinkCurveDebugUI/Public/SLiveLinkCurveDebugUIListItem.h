// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/Views/STableViewBase.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/SListView.h"

#include "LiveLinkDebugCurveNodeBase.h"

class SLiveLinkCurveDebugUIListItem
	: public SMultiColumnTableRow<TSharedPtr<FLiveLinkDebugCurveNodeBase>>
{
public:
	static FName NAME_CurveName;
	static FName NAME_CurveValue;

	SLATE_BEGIN_ARGS(SLiveLinkCurveDebugUIListItem)
		: _CurveInfo()
	{ }

		SLATE_ARGUMENT(TSharedPtr<FLiveLinkDebugCurveNodeBase>, CurveInfo)

	SLATE_END_ARGS()

public:

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTableView);

	virtual FText GetCurveName() const;

	virtual TOptional<float> GetCurveValue() const;

	virtual FSlateColor GetProgressFillColor() const;

	const FSlateBrush* GetProgressBackgroundImage() const;

	// SMultiColumnTableRow overrides
	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override;

private:

	TSharedPtr<FLiveLinkDebugCurveNodeBase> CurveInfo;
};