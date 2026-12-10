// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFConditions/UAFTimeRemainingCondition.h"

#include "AnimNode/UAFConditions/UAFConditionHelpers.h"
#include "Conditions/StateTreeConditionHelpers.h"
#include "StateTreeExecutionContext.h"
#include "UAFStateTreeTransitionPayloads.h"

#if WITH_EDITOR
#include "StateTreeNodeDescriptionHelpers.h"
#endif

#define LOCTEXT_NAMESPACE "UAFStateTreeConditions"

namespace UE::UAF::StateTree
{

bool FUAFTimeRemainingCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	FUAFAssetInstance* Instance = ConditionHelpers::GetVariablesOwner(Context, ContextHandle);
	
	FUAFStateTreeContext& ExecContext = Context.GetExternalData(ContextHandle);

	FUAFStateTreeContext::FPlaybackInfo PlaybackInfo;
	ExecContext.QueryPlaybackInfo(PlaybackInfo);

	double Resolved = PlaybackInfo.TimeLeft;
	// Blend durations are measured with the host's update context; a host without one cannot early out
	FUAFAnimGraphUpdateContext* UpdateContext = bEarlyOutForBlending ? ExecContext.GetUpdateContext() : nullptr;
	if (UpdateContext != nullptr)
	{
		const FUAFTransitionBlendPayload* BlendPayload = FindOwningTransitionPayload<FUAFTransitionBlendPayload>(Context);
		const FUAFTransitionDesc& Blend = (BlendPayload && BlendPayload->Transition.IsValid()) ? BlendPayload->Transition.Get() : GetDefaultTransitionDesc();
		Resolved -= Blend.GetDuration(*UpdateContext);
	}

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

EDataValidationResult FUAFTimeRemainingCondition::Compile(UE::StateTree::ICompileNodeContext& CompileContext)
{
	return ConditionHelpers::ValidateRequireBindings(this, StaticStruct(), CompileContext);
}

FText FUAFTimeRemainingCondition::GetDescription(const FGuid&, FStateTreeDataView,
	const IStateTreeBindingLookup&, EStateTreeNodeFormatting Formatting) const
{
	const FText LeftText = bEarlyOutForBlending ? LOCTEXT("TimeRemainingMinusBlend", "TimeRemaining - BlendTime") : LOCTEXT("Time Remaining", "TimeRemaining");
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
