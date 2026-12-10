// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AnimNode/UAFConditions/UAFVariableConditionBase.h"
#include "BindableValue/UAFBindableTypes.h"
#include "StateTreeTypes.h"

#include "UAFDistanceThresholdCondition.generated.h"

namespace UE::UAF::StateTree
{

// Compares the distance between two bindable positions against a distance value.
USTRUCT(MinimalAPI, DisplayName = "UAF Distance Threshold", meta = (Category = "Animation"))
struct FUAFDistanceThresholdCondition : public FUAFVariableConditionBase
{
	GENERATED_BODY()

	FUAFDistanceThresholdCondition() = default;

	bool TestCondition_Internal(FUAFAssetInstance* Instance) const;
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

#if WITH_EDITOR
	virtual EDataValidationResult Compile(UE::StateTree::ICompileNodeContext& CompileContext) override;

	virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView,
		const IStateTreeBindingLookup& BindingLookup,
		EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;
#endif

	// The position to measure from. Bind this to a variable or function.
	UPROPERTY(EditAnywhere, Category = Default, meta = (RequireBinding))
	FBindableVector Value;

	// The position to measure to.
	UPROPERTY(EditAnywhere, Category = Default)
	FBindableVector CompareValue;

	// How the measured distance is compared against Compare Distance.
	UPROPERTY(EditAnywhere, Category = Default)
	UE::StateTree::EComparisonOperator Operator = UE::StateTree::EComparisonOperator::Equal;

	// The distance to compare against, in world units.
	UPROPERTY(EditAnywhere, Category = Default)
	FBindableDouble CompareDistance;

	// Slack allowed on the comparison, in world units. Equal passes when the measured
	// distance lands within this much of Compare Distance.
	UPROPERTY(EditAnywhere, Category = Default, Meta = (ClampMin = "0.0"))
	double Tolerance = 1.0;
};

} // namespace UE::UAF::StateTree
