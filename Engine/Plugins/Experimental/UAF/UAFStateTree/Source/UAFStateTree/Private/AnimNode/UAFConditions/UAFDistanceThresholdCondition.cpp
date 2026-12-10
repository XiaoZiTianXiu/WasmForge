// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFConditions/UAFDistanceThresholdCondition.h"

#include "AnimNode/UAFConditions/UAFConditionHelpers.h"
#include "StateTreeExecutionContext.h"

#if WITH_EDITOR
#include "StateTreeNodeDescriptionHelpers.h"
#endif

#define LOCTEXT_NAMESPACE "UAFStateTreeConditions"

namespace UE::UAF::StateTree
{

bool FUAFDistanceThresholdCondition::TestCondition_Internal(FUAFAssetInstance* Instance) const
{
	const FVector Resolved = Value.GetValue(Instance);
	const FVector Compare = CompareValue.GetValue(Instance);
	const double Distance = FVector::Dist(Resolved, Compare);
	return ConditionHelpers::CompareWithTolerance(Distance, CompareDistance.GetValue(Instance),
		Tolerance, Operator);
}

bool FUAFDistanceThresholdCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	return TestCondition_Internal(ConditionHelpers::GetVariablesOwner(Context, ContextHandle));
}

#if WITH_EDITOR

EDataValidationResult FUAFDistanceThresholdCondition::Compile(UE::StateTree::ICompileNodeContext& CompileContext)
{
	return ConditionHelpers::ValidateRequireBindings(this, StaticStruct(), CompileContext);
}

FText FUAFDistanceThresholdCondition::GetDescription(const FGuid&, FStateTreeDataView,
	const IStateTreeBindingLookup&, EStateTreeNodeFormatting Formatting) const
{
	const FText ValueText = ConditionHelpers::GetBindableDisplayText(Value, Formatting, /*bRequireBinding=*/ true);
	const FText OperatorText = UE::StateTree::DescHelpers::GetOperatorText(Operator, Formatting);

	FText CompareText = ConditionHelpers::GetBindableDisplayText(CompareValue, Formatting);
	if (CompareText.IsEmpty())
	{
		CompareText = CompareValue.GetConstantValue().ToCompactText();
	}

	FNumberFormattingOptions Options;
	Options.MinimumFractionalDigits = 1;
	Options.MaximumFractionalDigits = 3;
	const FText DistanceText = ConditionHelpers::GetDoubleDisplayText(CompareDistance, Formatting);
	const FText ToleranceText = FText::AsNumber(Tolerance, &Options);

	if (Tolerance > 0.0)
	{
		const FText ToleranceFormat = (Formatting == EStateTreeNodeFormatting::RichText)
			? LOCTEXT("DistanceThresholdToleranceRich",
				"<s>distance</> {Value} <s>to</> {Compare} {Op} {Dist} +/- {Tol}")
			: LOCTEXT("DistanceThresholdTolerance", "distance {Value} to {Compare} {Op} {Dist} +/- {Tol}");

		return FText::FormatNamed(ToleranceFormat,
			TEXT("Value"), ValueText,
			TEXT("Compare"), CompareText,
			TEXT("Op"), OperatorText,
			TEXT("Dist"), DistanceText,
			TEXT("Tol"), ToleranceText);
	}

	const FText Format = (Formatting == EStateTreeNodeFormatting::RichText)
		? LOCTEXT("DistanceThresholdRich", "<s>distance</> {Value} <s>to</> {Compare} {Op} {Dist}")
		: LOCTEXT("DistanceThreshold", "distance {Value} to {Compare} {Op} {Dist}");

	return FText::FormatNamed(Format,
		TEXT("Value"), ValueText,
		TEXT("Compare"), CompareText,
		TEXT("Op"), OperatorText,
		TEXT("Dist"), DistanceText);
}

#endif // WITH_EDITOR

} // namespace UE::UAF::StateTree

#undef LOCTEXT_NAMESPACE
