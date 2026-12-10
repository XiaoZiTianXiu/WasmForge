// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFConditions/UAFTransformThresholdCondition.h"

#include "AnimNode/UAFConditions/UAFConditionHelpers.h"
#include "StateTreeExecutionContext.h"

#if WITH_EDITOR
#include "StateTreeNodeDescriptionHelpers.h"
#endif

#define LOCTEXT_NAMESPACE "UAFStateTreeConditions"

namespace UE::UAF::StateTree
{

bool FUAFTransformThresholdCondition::TestCondition_Internal(FUAFAssetInstance* Instance) const
{
	const FTransform Resolved = Value.GetValue(Instance);
	const FTransform Compare = CompareValue.GetValue(Instance);

	const bool bLocationNear = FVector::DistSquared(Resolved.GetLocation(), Compare.GetLocation()) <= FMath::Square(LocationTolerance);
	const double AngleRad = Resolved.GetRotation().AngularDistance(Compare.GetRotation());
	const bool bRotationNear = AngleRad <= FMath::DegreesToRadians(AngleToleranceDegrees);

	const bool bNear = bLocationNear && bRotationNear;
	return ConditionHelpers::ApplyEqualityOperator(Operator, bNear);
}

bool FUAFTransformThresholdCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	return TestCondition_Internal(ConditionHelpers::GetVariablesOwner(Context, ContextHandle));
}

#if WITH_EDITOR

EDataValidationResult FUAFTransformThresholdCondition::Compile(UE::StateTree::ICompileNodeContext& CompileContext)
{
	return ConditionHelpers::ValidateRequireBindings(this, StaticStruct(), CompileContext);
}

FText FUAFTransformThresholdCondition::GetDescription(const FGuid&, FStateTreeDataView,
	const IStateTreeBindingLookup&, EStateTreeNodeFormatting Formatting) const
{
	const FText ValueText = ConditionHelpers::GetBindableDisplayText(Value, Formatting, /*bRequireBinding=*/ true);
	const FText InvertText = UE::StateTree::DescHelpers::GetInvertText(Operator == EUAFEqualityOperator::NotEqual, Formatting);

	FText CompareText = ConditionHelpers::GetBindableDisplayText(CompareValue, Formatting);
	if (CompareText.IsEmpty())
	{
		CompareText = LOCTEXT("TransformThresholdTarget", "target");
	}

	const FText Format = (Formatting == EStateTreeNodeFormatting::RichText)
		? LOCTEXT("TransformThresholdRich", "{EmptyOrNot}{Value} <s>within</> {Compare}")
		: LOCTEXT("TransformThreshold", "{EmptyOrNot}{Value} within {Compare}");

	return FText::FormatNamed(Format,
		TEXT("EmptyOrNot"), InvertText,
		TEXT("Value"), ValueText,
		TEXT("Compare"), CompareText);
}

#endif // WITH_EDITOR

} // namespace UE::UAF::StateTree

#undef LOCTEXT_NAMESPACE
