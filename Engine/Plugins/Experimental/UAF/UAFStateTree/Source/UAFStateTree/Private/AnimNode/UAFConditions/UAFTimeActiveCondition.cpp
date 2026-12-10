// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFConditions/UAFTimeActiveCondition.h"

#include "AnimNode/UAFConditions/UAFConditionHelpers.h"
#include "Conditions/StateTreeConditionHelpers.h"
#include "StateTreeExecutionContext.h"

#if WITH_EDITOR
#include "StateTreeNodeDescriptionHelpers.h"
#endif

#define LOCTEXT_NAMESPACE "UAFStateTreeConditions"

namespace UE::UAF::StateTree
{

bool FUAFTimeActiveCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	FUAFAssetInstance* Instance = ConditionHelpers::GetVariablesOwner(Context, ContextHandle);
	
	FUAFStateTreeContext& ExecContext = Context.GetExternalData(ContextHandle);

	FUAFStateTreeContext::FPlaybackInfo PlaybackInfo;
	ExecContext.QueryPlaybackInfo(PlaybackInfo);
	
	const double Resolved = PlaybackInfo.PlaybackRatio * PlaybackInfo.Duration;
	const double Compare = CompareValue.GetValue(Instance);

	if (Tolerance > 0.0)
	{
		if (Operator == UE::StateTree::EComparisonOperator::Equal)
		{
			return FMath::Abs(Resolved - Compare) <= Tolerance;
		}
		if (Operator == UE::StateTree::EComparisonOperator::NotEqual)
		{
			return FMath::Abs(Resolved - Compare) > Tolerance;
		}
	}

	return UE::StateTree::Conditions::CompareNumbers(Resolved, Compare, Operator);
}

#if WITH_EDITOR

EDataValidationResult FUAFTimeActiveCondition::Compile(UE::StateTree::ICompileNodeContext& CompileContext)
{
	return ConditionHelpers::ValidateRequireBindings(this, StaticStruct(), CompileContext);
}

FText FUAFTimeActiveCondition::GetDescription(const FGuid&, FStateTreeDataView,
	const IStateTreeBindingLookup&, EStateTreeNodeFormatting Formatting) const
{
	const FText LeftText = LOCTEXT("Time Active", "TimeActive");
	const FText RightText = ConditionHelpers::GetDoubleDisplayText(CompareValue, Formatting);
	const FText OperatorText = UE::StateTree::DescHelpers::GetOperatorText(Operator, Formatting);

	if (Tolerance > 0.0
		&& (Operator == UE::StateTree::EComparisonOperator::Equal
			|| Operator == UE::StateTree::EComparisonOperator::NotEqual))
	{
		FNumberFormattingOptions Options;
		Options.MinimumFractionalDigits = 1;
		Options.MaximumFractionalDigits = 3;
		const FText ToleranceText = FText::AsNumber(Tolerance, &Options);

		return FText::FormatNamed(
			LOCTEXT("FloatCompareTolerance", "{Left} {Op} {Right} +/- {Tol}"),
			TEXT("Left"), LeftText,
			TEXT("Op"), OperatorText,
			TEXT("Right"), RightText,
			TEXT("Tol"), ToleranceText);
	}

	return FText::FormatNamed(
		LOCTEXT("FloatCompare", "{Left} {Op} {Right}"),
		TEXT("Left"), LeftText,
		TEXT("Op"), OperatorText,
		TEXT("Right"), RightText);
}

#endif // WITH_EDITOR

} // namespace UE::UAF::StateTree

#undef LOCTEXT_NAMESPACE
