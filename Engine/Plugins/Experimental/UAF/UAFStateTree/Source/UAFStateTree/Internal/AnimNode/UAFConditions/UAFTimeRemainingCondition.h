// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AnimNode/UAFConditions/UAFVariableConditionBase.h"
#include "BindableValue/UAFBindableTypes.h"
#include "StateTreeTypes.h"

#include "UAFTimeRemainingCondition.generated.h"

namespace UE::UAF::StateTree
{

// Compares time remaining in the current state's animation to a constant or bound value.
USTRUCT(MinimalAPI, DisplayName = "Animation Time Remaining", meta = (Category = "Animation"))
struct FUAFTimeRemainingCondition : public FUAFVariableConditionBase
{
	GENERATED_BODY()

	FUAFTimeRemainingCondition() = default;

	bool TestCondition_Internal(FUAFAssetInstance* Instance) const;
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

#if WITH_EDITOR
	virtual EDataValidationResult Compile(UE::StateTree::ICompileNodeContext& CompileContext) override;

	virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView,
		const IStateTreeBindingLookup& BindingLookup,
		EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;
#endif

	UPROPERTY(EditAnywhere, Category = Default)
	UE::StateTree::EComparisonOperator Operator = UE::StateTree::EComparisonOperator::LessOrEqual;
	
	// Time in seconds, to compare against the current time remaining in the playing UAF Animation
	UPROPERTY(EditAnywhere, Category = Default)
	FBindableDouble CompareValue = 0.25;

	// Shorten the time remaining by the length of the blend this transition will use (its UAF Blend payload, else the
	// blend stack default), so the next animation starts blending in before this one runs out.
	UPROPERTY(EditAnywhere, Category = Default)
	bool bEarlyOutForBlending = true;

	// Tolerance for equality checks. When > 0, Equal means |Value - CompareValue| <= Tolerance.
	UPROPERTY(EditAnywhere, Category = Default, Meta = (ClampMin = "0.0"))
	double Tolerance = 0.001;
};

} // namespace UE::UAF::StateTree
