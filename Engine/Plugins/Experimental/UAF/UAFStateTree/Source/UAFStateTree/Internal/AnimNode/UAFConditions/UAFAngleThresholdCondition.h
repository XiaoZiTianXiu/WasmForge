// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AnimNode/UAFConditions/UAFVariableConditionBase.h"
#include "BindableValue/UAFBindableTypes.h"
#include "StateTreeTypes.h"

#include "UAFAngleThresholdCondition.generated.h"

namespace UE::UAF::StateTree
{

// Compares the angular distance between two bindable angles against an angle value, with
// wrap-around awareness (359 and 1 in degrees are 2 apart, not 358).
USTRUCT(MinimalAPI, DisplayName = "UAF Angle Distance Threshold", meta = (Category = "Animation"))
struct FUAFAngleThresholdCondition : public FUAFVariableConditionBase
{
	GENERATED_BODY()

	FUAFAngleThresholdCondition() = default;

	bool TestCondition_Internal(FUAFAssetInstance* Instance) const;
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

#if WITH_EDITOR
	virtual EDataValidationResult Compile(UE::StateTree::ICompileNodeContext& CompileContext) override;

	virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView,
		const IStateTreeBindingLookup& BindingLookup,
		EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;
#endif

	// The angle to measure from. Bind this to a variable or function.
	UPROPERTY(EditAnywhere, Category = Default, meta = (RequireBinding))
	FBindableFloat Value;

	// The angle to measure to.
	UPROPERTY(EditAnywhere, Category = Default)
	FBindableFloat CompareValue;

	// How the measured angular distance is compared against Compare Angle Distance.
	UPROPERTY(EditAnywhere, Category = Default)
	UE::StateTree::EComparisonOperator Operator = UE::StateTree::EComparisonOperator::Equal;

	// The angular distance to compare against, in the unit selected by Unit.
	UPROPERTY(EditAnywhere, Category = Default)
	FBindableFloat CompareAngleDistance;

	// Slack allowed on the comparison. Equal passes when the measured angular distance lands
	// within this much of Compare Angle Distance.
	UPROPERTY(EditAnywhere, Category = Default, Meta = (ClampMin = "0.0"))
	float Tolerance = 1.0f;

	// The unit that Compare Angle Distance, Tolerance and both angle inputs are expressed in.
	UPROPERTY(EditAnywhere, Category = Default)
	EUAFAngleUnit Unit = EUAFAngleUnit::Degrees;
};

} // namespace UE::UAF::StateTree
