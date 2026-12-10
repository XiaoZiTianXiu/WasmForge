// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaRundownPageTextFilter.h"

#include "AvaRundownPageFilterExpressionContext.h"
#include "Rundown/Factories/Filters/AvaRundownFactoriesUtils.h"

FAvaRundownPageTextFilter::FAvaRundownPageTextFilter()
	: TextFilterExpressionContext(MakeShared<FAvaRundownPageFilterExpressionContext>())
	, TextFilterExpressionEvaluator(ETextFilterExpressionEvaluatorMode::Complex)
{
}

bool FAvaRundownPageTextFilter::PassesFilter(const FAvaRundownPage& InItem) const
{
	const bool bMatched = TextFilterExpressionEvaluator.TestTextFilter(*TextFilterExpressionContext);
	TextFilterExpressionContext->ClearItem();
	return bMatched;
}

FText FAvaRundownPageTextFilter::GetFilterText() const
{
	return TextFilterExpressionEvaluator.GetFilterText();
}

void FAvaRundownPageTextFilter::SetFilterText(const FText& InFilterText)
{
	if (TextFilterExpressionEvaluator.SetFilterText(InFilterText))
	{
		OnChanged().Broadcast();
	}
}

void FAvaRundownPageTextFilter::SetItem(const FAvaRundownPage& InItem, const UAvaRundown* InRundown, EAvaRundownSearchListType InRundownSearchListType) const
{
	TextFilterExpressionContext->SetItem(InItem, InRundown, InRundownSearchListType);
}
