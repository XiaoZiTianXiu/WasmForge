// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFConditions/UAFObjectIsValidCondition.h"

#include "AnimNode/UAFConditions/UAFConditionHelpers.h"
#include "StateTreeExecutionContext.h"

#define LOCTEXT_NAMESPACE "UAFStateTreeConditions"

namespace UE::UAF::StateTree
{

bool FUAFObjectIsValidCondition::TestCondition_Internal(FUAFAssetInstance* Instance) const
{
	const bool bValid = ::IsValid(Value.GetValue(Instance));
	return ConditionHelpers::ApplyEqualityOperator(Operator, bValid);
}

bool FUAFObjectIsValidCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	return TestCondition_Internal(ConditionHelpers::GetVariablesOwner(Context, ContextHandle));
}

#if WITH_EDITOR

EDataValidationResult FUAFObjectIsValidCondition::Compile(UE::StateTree::ICompileNodeContext& CompileContext)
{
	return ConditionHelpers::ValidateRequireBindings(this, StaticStruct(), CompileContext);
}

FText FUAFObjectIsValidCondition::GetDescription(const FGuid&, FStateTreeDataView,
	const IStateTreeBindingLookup&, EStateTreeNodeFormatting Formatting) const
{
	const FText ValueText = ConditionHelpers::GetBindableDisplayText(Value, Formatting, /*bRequireBinding=*/ true);

	if (Operator == EUAFEqualityOperator::NotEqual)
	{
		const FText Format = (Formatting == EStateTreeNodeFormatting::RichText)
			? LOCTEXT("ObjectIsNullRich", "{Value} <s>is Null</>")
			: LOCTEXT("ObjectIsNull", "{Value} is Null");

		return FText::FormatNamed(Format, TEXT("Value"), ValueText);
	}

	const FText Format = (Formatting == EStateTreeNodeFormatting::RichText)
		? LOCTEXT("ObjectIsValidRich", "{Value} <s>is Valid</>")
		: LOCTEXT("ObjectIsValid", "{Value} is Valid");

	return FText::FormatNamed(Format, TEXT("Value"), ValueText);
}

#endif // WITH_EDITOR

} // namespace UE::UAF::StateTree

#undef LOCTEXT_NAMESPACE
