// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFConditions/UAFIsLoopingCondition.h"

#include "AnimNode/UAFConditions/UAFConditionHelpers.h"
#include "Conditions/StateTreeConditionHelpers.h"
#include "StateTreeExecutionContext.h"

#if WITH_EDITOR
#include "StateTreeNodeDescriptionHelpers.h"
#endif

#define LOCTEXT_NAMESPACE "UAFStateTreeConditions"

namespace UE::UAF::StateTree
{

bool FUAFIsLoopingCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	FUAFAssetInstance* Instance = ConditionHelpers::GetVariablesOwner(Context, ContextHandle);
	
	FUAFStateTreeContext& ExecContext = Context.GetExternalData(ContextHandle);

	FUAFStateTreeContext::FPlaybackInfo PlaybackInfo;
	ExecContext.QueryPlaybackInfo(PlaybackInfo);
	
	const bool Resolved = PlaybackInfo.bIsLooping;
	const bool Compare = CompareValue.GetValue(Instance);

	// UProperty meta ensures only two valid enum types
	check(Operator == UE::StateTree::EComparisonOperator::Equal || Operator == UE::StateTree::EComparisonOperator::NotEqual)

	if (Operator == UE::StateTree::EComparisonOperator::Equal)
	{
		return Resolved == Compare;
	}
	else if (Operator == UE::StateTree::EComparisonOperator::NotEqual)
	{
		return Resolved != Compare;
	}

	return false;
}

#if WITH_EDITOR

EDataValidationResult FUAFIsLoopingCondition::Compile(UE::StateTree::ICompileNodeContext& CompileContext)
{
	return ConditionHelpers::ValidateRequireBindings(this, StaticStruct(), CompileContext);
}

FText FUAFIsLoopingCondition::GetDescription(const FGuid&, FStateTreeDataView,
	const IStateTreeBindingLookup&, EStateTreeNodeFormatting Formatting) const
{
	const FText LeftText = LOCTEXT("Is Looping", "IsLooping");
	const FText RightText = ConditionHelpers::GetBoolDisplayText(CompareValue, Formatting);
	const FText OperatorText = UE::StateTree::DescHelpers::GetOperatorText(Operator, Formatting);

	return FText::FormatNamed(
		LOCTEXT("IsLoopingCondition", "{Left} {Op} {Right}"),
		TEXT("Left"), LeftText,
		TEXT("Op"), OperatorText,
		TEXT("Right"), RightText);
}

#endif // WITH_EDITOR

} // namespace UE::UAF::StateTree

#undef LOCTEXT_NAMESPACE
