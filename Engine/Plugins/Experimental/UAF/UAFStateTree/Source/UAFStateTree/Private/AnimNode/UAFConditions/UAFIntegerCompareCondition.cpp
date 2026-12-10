// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFConditions/UAFIntegerCompareCondition.h"

#include "AnimNode/UAFConditions/UAFConditionHelpers.h"
#include "Conditions/StateTreeConditionHelpers.h"
#include "StateTreeExecutionContext.h"

#if WITH_EDITOR
#include "StateTreeNodeDescriptionHelpers.h"
#endif

#define LOCTEXT_NAMESPACE "UAFStateTreeConditions"

namespace UE::UAF::StateTree
{

bool FUAFIntegerCompareCondition::TestCondition_Internal(FUAFAssetInstance* Instance) const
{
	const int64 Resolved = Value.GetValue(Instance);
	const int64 Compare = CompareValue.GetValue(Instance);
	return UE::StateTree::Conditions::CompareNumbers(Resolved, Compare, Operator);
}

bool FUAFIntegerCompareCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	return TestCondition_Internal(ConditionHelpers::GetVariablesOwner(Context, ContextHandle));
}

#if WITH_EDITOR

EDataValidationResult FUAFIntegerCompareCondition::Compile(UE::StateTree::ICompileNodeContext& CompileContext)
{
	return ConditionHelpers::ValidateRequireBindings(this, StaticStruct(), CompileContext);
}

FText FUAFIntegerCompareCondition::GetDescription(const FGuid&, FStateTreeDataView,
	const IStateTreeBindingLookup&, EStateTreeNodeFormatting Formatting) const
{
	const FText LeftText = ConditionHelpers::GetInt64DisplayText(Value, Formatting, /*bRequireBinding=*/ true);
	const FText RightText = ConditionHelpers::GetInt64DisplayText(CompareValue, Formatting);
	const FText OperatorText = UE::StateTree::DescHelpers::GetOperatorText(Operator, Formatting);

	return FText::FormatNamed(
		LOCTEXT("IntegerCompare", "{Left} {Op} {Right}"),
		TEXT("Left"), LeftText,
		TEXT("Op"), OperatorText,
		TEXT("Right"), RightText);
}

#endif // WITH_EDITOR

} // namespace UE::UAF::StateTree

#undef LOCTEXT_NAMESPACE
