// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFConditions/UAFQuatThresholdCondition.h"

#include "AnimNode/UAFConditions/UAFConditionHelpers.h"
#include "StateTreeExecutionContext.h"

#if WITH_EDITOR
#include "StateTreeNodeDescriptionHelpers.h"
#endif

#define LOCTEXT_NAMESPACE "UAFStateTreeConditions"

namespace UE::UAF::StateTree
{

bool FUAFQuatThresholdCondition::TestCondition_Internal(FUAFAssetInstance* Instance) const
{
	const FQuat Resolved = Value.GetValue(Instance);
	const FQuat Compare = CompareValue.GetValue(Instance);
	const double AngleDegrees = FMath::RadiansToDegrees(Resolved.AngularDistance(Compare));
	return ConditionHelpers::CompareWithTolerance(AngleDegrees, CompareAngleDegrees.GetValue(Instance),
		AngleToleranceDegrees, Operator);
}

bool FUAFQuatThresholdCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	return TestCondition_Internal(ConditionHelpers::GetVariablesOwner(Context, ContextHandle));
}

#if WITH_EDITOR

EDataValidationResult FUAFQuatThresholdCondition::Compile(UE::StateTree::ICompileNodeContext& CompileContext)
{
	return ConditionHelpers::ValidateRequireBindings(this, StaticStruct(), CompileContext);
}

FText FUAFQuatThresholdCondition::GetDescription(const FGuid&, FStateTreeDataView,
	const IStateTreeBindingLookup&, EStateTreeNodeFormatting Formatting) const
{
	const FText ValueText = ConditionHelpers::GetBindableDisplayText(Value, Formatting, /*bRequireBinding=*/ true);
	const FText OperatorText = UE::StateTree::DescHelpers::GetOperatorText(Operator, Formatting);
	const FText AngleText = ConditionHelpers::GetDoubleDisplayText(CompareAngleDegrees, Formatting);

	FText CompareText = ConditionHelpers::GetBindableDisplayText(CompareValue, Formatting);
	if (CompareText.IsEmpty())
	{
		CompareText = LOCTEXT("QuatThresholdTarget", "target");
	}

	FNumberFormattingOptions Options;
	Options.MinimumFractionalDigits = 1;
	Options.MaximumFractionalDigits = 3;
	const FText ToleranceText = FText::AsNumber(AngleToleranceDegrees, &Options);

	if (AngleToleranceDegrees > 0.0)
	{
		const FText ToleranceFormat = (Formatting == EStateTreeNodeFormatting::RichText)
			? LOCTEXT("QuatThresholdToleranceRich",
				"<s>angle</> {Value} <s>to</> {Compare} {Op} {Angle} +/- {Tol} <s>deg</>")
			: LOCTEXT("QuatThresholdTolerance", "angle {Value} to {Compare} {Op} {Angle} +/- {Tol} deg");

		return FText::FormatNamed(ToleranceFormat,
			TEXT("Value"), ValueText,
			TEXT("Compare"), CompareText,
			TEXT("Op"), OperatorText,
			TEXT("Angle"), AngleText,
			TEXT("Tol"), ToleranceText);
	}

	const FText Format = (Formatting == EStateTreeNodeFormatting::RichText)
		? LOCTEXT("QuatThresholdRich", "<s>angle</> {Value} <s>to</> {Compare} {Op} {Angle} <s>deg</>")
		: LOCTEXT("QuatThreshold", "angle {Value} to {Compare} {Op} {Angle} deg");

	return FText::FormatNamed(Format,
		TEXT("Value"), ValueText,
		TEXT("Compare"), CompareText,
		TEXT("Op"), OperatorText,
		TEXT("Angle"), AngleText);
}

#endif // WITH_EDITOR

} // namespace UE::UAF::StateTree

#undef LOCTEXT_NAMESPACE
