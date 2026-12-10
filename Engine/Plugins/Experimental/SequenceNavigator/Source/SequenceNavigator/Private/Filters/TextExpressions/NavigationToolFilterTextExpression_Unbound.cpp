// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavigationToolFilterTextExpression_Unbound.h"

#define LOCTEXT_NAMESPACE "NavigationToolFilterTextExpression_Unbound"

namespace UE::SequenceNavigator
{

using namespace Sequencer;

FNavigationToolFilterTextExpression_Unbound::FNavigationToolFilterTextExpression_Unbound(INavigationToolFilterBar& InFilterInterface)
	: FNavigationToolFilterTextExpressionContext(InFilterInterface)
{
}

TSet<FName> FNavigationToolFilterTextExpression_Unbound::GetKeys() const
{
	return { TEXT("Unbound") };
}

ESequencerTextFilterValueType FNavigationToolFilterTextExpression_Unbound::GetValueType() const
{
	return ESequencerTextFilterValueType::String;
}

FText FNavigationToolFilterTextExpression_Unbound::GetDescription() const
{
	return LOCTEXT("ExpressionDescription", "Filter by Sequences that contain unbound tracks");
}

bool FNavigationToolFilterTextExpression_Unbound::TestComplexExpression(const FName& InKey
	, const FTextFilterString& InValue
	, const ETextFilterComparisonOperation InComparisonOperation
	, const ETextFilterTextComparisonMode InTextComparisonMode) const
{
	if (!FNavigationToolFilterTextExpressionContext::TestComplexExpression(InKey, InValue, InComparisonOperation, InTextComparisonMode))
	{
		return true;
	}

	/*if (const FNavigationToolViewModelPtr FilterItem = WeakFilterItem.Pin())
	{
		const FString Label = FilterItem->GetDisplayName().ToString();
		const bool bPassed = TextFilterUtils::TestComplexExpression(Label, InValue, InComparisonOperation, InTextComparisonMode);
		return bPassed;
	}*/

	return false;
}

} // namespace UE::SequenceNavigator

#undef LOCTEXT_NAMESPACE
