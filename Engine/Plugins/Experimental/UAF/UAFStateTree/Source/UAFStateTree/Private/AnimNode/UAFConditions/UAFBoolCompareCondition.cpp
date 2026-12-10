// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFConditions/UAFBoolCompareCondition.h"

#include "AnimNode/UAFConditions/UAFConditionHelpers.h"
#include "StateTreeExecutionContext.h"

#if WITH_EDITOR
#include "StateTreeNodeDescriptionHelpers.h"
#endif

#define LOCTEXT_NAMESPACE "UAFStateTreeConditions"

namespace UE::UAF::StateTree
{

bool FUAFBoolCompareCondition::TestCondition_Internal(FUAFAssetInstance* Instance) const
{
	const bool bResolved = Value.GetValue(Instance);
	const bool bCompare = CompareValue.GetValue(Instance);
	const bool bEqual = (bResolved == bCompare);
	return ConditionHelpers::ApplyEqualityOperator(Operator, bEqual);
}

bool FUAFBoolCompareCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	return TestCondition_Internal(ConditionHelpers::GetVariablesOwner(Context, ContextHandle));
}

#if WITH_EDITOR

EDataValidationResult FUAFBoolCompareCondition::Compile(UE::StateTree::ICompileNodeContext& CompileContext)
{
	return ConditionHelpers::ValidateRequireBindings(this, StaticStruct(), CompileContext);
}

FText FUAFBoolCompareCondition::GetDescription(const FGuid&, FStateTreeDataView,
	const IStateTreeBindingLookup&, EStateTreeNodeFormatting Formatting) const
{
	const FText LeftText = ConditionHelpers::GetBoolDisplayText(Value, Formatting, /*bRequireBinding=*/ true);
	const FText RightText = ConditionHelpers::GetBoolDisplayText(CompareValue, Formatting);
	const FText InvertText = UE::StateTree::DescHelpers::GetInvertText(Operator == EUAFEqualityOperator::NotEqual, Formatting);

	const FText Format = (Formatting == EStateTreeNodeFormatting::RichText)
		? LOCTEXT("BoolCompareRich", "{EmptyOrNot}{Left} <s>==</> {Right}")
		: LOCTEXT("BoolCompare", "{EmptyOrNot}{Left} == {Right}");

	return FText::FormatNamed(Format,
		TEXT("EmptyOrNot"), InvertText,
		TEXT("Left"), LeftText,
		TEXT("Right"), RightText);
}

#endif // WITH_EDITOR

} // namespace UE::UAF::StateTree

#undef LOCTEXT_NAMESPACE
