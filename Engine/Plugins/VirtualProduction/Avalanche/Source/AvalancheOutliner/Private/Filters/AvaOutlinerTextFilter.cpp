// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Filters/AvaOutlinerTextFilter.h"
#include "Filters/AvaOutlinerFilterExpressionContext.h"

FAvaOutlinerTextFilter::FAvaOutlinerTextFilter()
	: TextFilterExpressionContext(MakeShared<FAvaOutlinerFilterExpressionContext>())
	, TextFilterExpressionEvaluator(ETextFilterExpressionEvaluatorMode::Complex)
{
}

bool FAvaOutlinerTextFilter::PassesFilter(FAvaOutlinerFilterType InItem) const
{
	TextFilterExpressionContext->SetItem(InItem);
	const bool bMatched = TextFilterExpressionEvaluator.TestTextFilter(*TextFilterExpressionContext);
	TextFilterExpressionContext->ClearItem();
	return bMatched;
}

FText FAvaOutlinerTextFilter::GetFilterText() const
{
	return TextFilterExpressionEvaluator.GetFilterText();
}

void FAvaOutlinerTextFilter::SetFilterText(const FText& InFilterText)
{
	if (TextFilterExpressionEvaluator.SetFilterText(InFilterText))
	{
		OnChanged().Broadcast();
	}
}
