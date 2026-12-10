// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFConditions/UAFAngleThresholdCondition.h"

#include "AnimNode/UAFConditions/UAFConditionHelpers.h"
#include "StateTreeExecutionContext.h"

#if WITH_EDITOR
#include "StateTreeNodeDescriptionHelpers.h"
#endif

#define LOCTEXT_NAMESPACE "UAFStateTreeConditions"

namespace UE::UAF::StateTree
{

bool FUAFAngleThresholdCondition::TestCondition_Internal(FUAFAssetInstance* Instance) const
{
	const float Resolved = Value.GetValue(Instance);
	const float Compare = CompareValue.GetValue(Instance);
	// FindDeltaAngle* returns the signed shortest-arc difference, handling wrap-around.
	const float Delta = (Unit == EUAFAngleUnit::Degrees)
		? FMath::FindDeltaAngleDegrees(Resolved, Compare)
		: FMath::FindDeltaAngleRadians(Resolved, Compare);
	return ConditionHelpers::CompareWithTolerance(FMath::Abs(Delta),
		CompareAngleDistance.GetValue(Instance), Tolerance, Operator);
}

bool FUAFAngleThresholdCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	return TestCondition_Internal(ConditionHelpers::GetVariablesOwner(Context, ContextHandle));
}

#if WITH_EDITOR

EDataValidationResult FUAFAngleThresholdCondition::Compile(UE::StateTree::ICompileNodeContext& CompileContext)
{
	return ConditionHelpers::ValidateRequireBindings(this, StaticStruct(), CompileContext);
}

FText FUAFAngleThresholdCondition::GetDescription(const FGuid&, FStateTreeDataView,
	const IStateTreeBindingLookup&, EStateTreeNodeFormatting Formatting) const
{
	const FText ValueText = ConditionHelpers::GetBindableDisplayText(Value, Formatting, /*bRequireBinding=*/ true);
	const FText OperatorText = UE::StateTree::DescHelpers::GetOperatorText(Operator, Formatting);
	const FText CompareText = ConditionHelpers::GetFloatDisplayText(CompareValue, Formatting);
	const FText AngleText = ConditionHelpers::GetFloatDisplayText(CompareAngleDistance, Formatting);

	FNumberFormattingOptions Options;
	Options.MinimumFractionalDigits = 1;
	Options.MaximumFractionalDigits = 3;
	const FText ToleranceText = FText::AsNumber(Tolerance, &Options);

	if (Tolerance > 0.0f)
	{
		const FText ToleranceFormat = (Formatting == EStateTreeNodeFormatting::RichText)
			? LOCTEXT("AngleThresholdToleranceRich",
				"<s>angle</> {Value} <s>to</> {Compare} {Op} {Angle} +/- {Tol}")
			: LOCTEXT("AngleThresholdTolerance", "angle {Value} to {Compare} {Op} {Angle} +/- {Tol}");

		return FText::FormatNamed(ToleranceFormat,
			TEXT("Value"), ValueText,
			TEXT("Compare"), CompareText,
			TEXT("Op"), OperatorText,
			TEXT("Angle"), AngleText,
			TEXT("Tol"), ToleranceText);
	}

	const FText Format = (Formatting == EStateTreeNodeFormatting::RichText)
		? LOCTEXT("AngleThresholdRich", "<s>angle</> {Value} <s>to</> {Compare} {Op} {Angle}")
		: LOCTEXT("AngleThreshold", "angle {Value} to {Compare} {Op} {Angle}");

	return FText::FormatNamed(Format,
		TEXT("Value"), ValueText,
		TEXT("Compare"), CompareText,
		TEXT("Op"), OperatorText,
		TEXT("Angle"), AngleText);
}

#endif // WITH_EDITOR

} // namespace UE::UAF::StateTree

#undef LOCTEXT_NAMESPACE
