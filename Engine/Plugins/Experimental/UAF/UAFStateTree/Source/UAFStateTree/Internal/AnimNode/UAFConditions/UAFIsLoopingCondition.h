// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AnimNode/UAFConditions/UAFVariableConditionBase.h"
#include "BindableValue/UAFBindableTypes.h"
#include "StateTreeTypes.h"

#include "UAFIsLoopingCondition.generated.h"

namespace UE::UAF::StateTree
{

// Returns if current anim is looping or not, compared against provided value.
USTRUCT(MinimalAPI, DisplayName = "Animation Is Looping", meta = (Category = "Animation"))
struct FUAFIsLoopingCondition : public FUAFVariableConditionBase
{
	GENERATED_BODY()

	FUAFIsLoopingCondition() = default;

	bool TestCondition_Internal(FUAFAssetInstance* Instance) const;
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

#if WITH_EDITOR
	virtual EDataValidationResult Compile(UE::StateTree::ICompileNodeContext& CompileContext) override;

	virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView,
		const IStateTreeBindingLookup& BindingLookup,
		EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;
#endif

	UPROPERTY(EditAnywhere, Category = Default, meta = (InvalidEnumValues = "Less, LessOrEqual, GreaterOrEqual, Greater"))
	UE::StateTree::EComparisonOperator Operator = UE::StateTree::EComparisonOperator::Equal;
	
	// Looping state to compare actual looping state against
	UPROPERTY(EditAnywhere, Category = Default)
	FBindableBool CompareValue = true;
};

} // namespace UE::UAF::StateTree
