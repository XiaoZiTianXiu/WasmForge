// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AnimNode/UAFConditions/UAFVariableConditionBase.h"
#include "BindableValue/UAFBindableTypes.h"
#include "StateTreeTypes.h"

#include "UAFTimeActiveCondition.generated.h"

namespace UE::UAF::StateTree
{

// Compares time active in the current state's animation to a constant or bound value.
USTRUCT(MinimalAPI, DisplayName = "Animation Time Active", meta = (Category = "Animation"))
struct FUAFTimeActiveCondition : public FUAFVariableConditionBase
{
	GENERATED_BODY()

	FUAFTimeActiveCondition() = default;

	bool TestCondition_Internal(FUAFAssetInstance* Instance) const;
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

#if WITH_EDITOR
	virtual EDataValidationResult Compile(UE::StateTree::ICompileNodeContext& CompileContext) override;

	virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView,
		const IStateTreeBindingLookup& BindingLookup,
		EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;
#endif

	UPROPERTY(EditAnywhere, Category = Default)
	UE::StateTree::EComparisonOperator Operator = UE::StateTree::EComparisonOperator::GreaterOrEqual;
	
	// Time in seconds, to compare against the current time active in the playing UAF Animation
	UPROPERTY(EditAnywhere, Category = Default)
	FBindableDouble CompareValue = 0.25;

	// Tolerance for equality checks. When > 0, Equal means |Value - CompareValue| <= Tolerance.
	UPROPERTY(EditAnywhere, Category = Default, Meta = (ClampMin = "0.0"))
	double Tolerance = 0.001;
};

} // namespace UE::UAF::StateTree
