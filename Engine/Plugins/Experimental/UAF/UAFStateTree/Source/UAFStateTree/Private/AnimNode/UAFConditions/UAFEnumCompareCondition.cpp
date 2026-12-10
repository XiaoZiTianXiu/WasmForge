// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFConditions/UAFEnumCompareCondition.h"

#include "AnimNode/UAFConditions/UAFConditionHelpers.h"
#include "StateTreeExecutionContext.h"

#if WITH_EDITOR
#include "StateTreeNodeDescriptionHelpers.h"
#endif

#define LOCTEXT_NAMESPACE "UAFStateTreeConditions"

namespace UE::UAF::StateTree
{

bool FUAFEnumCompareCondition::TestCondition_Internal(FUAFAssetInstance* Instance) const
{
	const int32 Resolved = Value.GetValue(Instance);
	const int32 Compare = CompareValue.GetValue(Instance);
	const bool bEqual = (Resolved == Compare);
	return ConditionHelpers::ApplyEqualityOperator(Operator, bEqual);
}

bool FUAFEnumCompareCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	return TestCondition_Internal(ConditionHelpers::GetVariablesOwner(Context, ContextHandle));
}

#if WITH_EDITOR

EDataValidationResult FUAFEnumCompareCondition::Compile(UE::StateTree::ICompileNodeContext& CompileContext)
{
	return ConditionHelpers::ValidateRequireBindings(this, StaticStruct(), CompileContext);
}

FText FUAFEnumCompareCondition::GetDescription(const FGuid&, FStateTreeDataView,
	const IStateTreeBindingLookup&, EStateTreeNodeFormatting Formatting) const
{
	const FText LeftText = ConditionHelpers::GetEnumDisplayText(Value, Formatting, /*bRequireBinding=*/ true);
	const FText RightText = ConditionHelpers::GetEnumDisplayText(CompareValue, Formatting);
	const FText InvertText = UE::StateTree::DescHelpers::GetInvertText(Operator == EUAFEqualityOperator::NotEqual, Formatting);

	const FText Format = (Formatting == EStateTreeNodeFormatting::RichText)
		? LOCTEXT("EnumCompareRich", "{EmptyOrNot}{Left} <s>==</> {Right}")
		: LOCTEXT("EnumCompare", "{EmptyOrNot}{Left} == {Right}");

	return FText::FormatNamed(Format,
		TEXT("EmptyOrNot"), InvertText,
		TEXT("Left"), LeftText,
		TEXT("Right"), RightText);
}

void FUAFEnumCompareCondition::PostEditNodeChangeChainProperty(
	const FPropertyChangedChainEvent& PropertyChangedEvent,
	FStateTreeDataView /*InstanceDataView*/)
{
	// DispatchPostEditToNodes rewrites MemberProperty to be node-relative (the property
	// directly under the condition struct, e.g. Value / CompareValue / Operator), while
	// the chain's head stays at the root UObject property. Use MemberProperty to detect
	// which top-level field changed.
	if (PropertyChangedEvent.MemberProperty == nullptr)
	{
		return;
	}

	static const FName ValuePropertyName = GET_MEMBER_NAME_CHECKED(FUAFEnumCompareCondition, Value);
	if (PropertyChangedEvent.MemberProperty->GetFName() != ValuePropertyName)
	{
		return;
	}

	UEnum* const SourceEnum = Value.GetEnumClass();
	if (SourceEnum == CompareValue.GetEnumClass())
	{
		return;
	}

	CompareValue.SetEnumClass(SourceEnum);
}

#endif // WITH_EDITOR

} // namespace UE::UAF::StateTree

#undef LOCTEXT_NAMESPACE
