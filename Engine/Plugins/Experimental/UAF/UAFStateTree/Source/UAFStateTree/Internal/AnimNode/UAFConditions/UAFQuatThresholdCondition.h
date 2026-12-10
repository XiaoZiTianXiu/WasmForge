// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AnimNode/UAFConditions/UAFVariableConditionBase.h"
#include "BindableValue/UAFBindableTypes.h"
#include "StateTreeTypes.h"

#include "UAFQuatThresholdCondition.generated.h"

namespace UE::UAF::StateTree
{

// Compares the angle between two bindable rotations against an angle in degrees.
USTRUCT(MinimalAPI, DisplayName = "UAF Quat Threshold", meta = (Category = "Animation"))
struct FUAFQuatThresholdCondition : public FUAFVariableConditionBase
{
	GENERATED_BODY()

	FUAFQuatThresholdCondition() = default;

	bool TestCondition_Internal(FUAFAssetInstance* Instance) const;
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

#if WITH_EDITOR
	virtual EDataValidationResult Compile(UE::StateTree::ICompileNodeContext& CompileContext) override;

	virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView,
		const IStateTreeBindingLookup& BindingLookup,
		EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;
#endif

	// The rotation to measure from. Bind this to a variable or function.
	UPROPERTY(EditAnywhere, Category = Default, meta = (RequireBinding))
	FBindableQuat Value;

	// The rotation to measure to.
	UPROPERTY(EditAnywhere, Category = Default)
	FBindableQuat CompareValue;

	// How the measured angle is compared against Compare Angle Degrees.
	UPROPERTY(EditAnywhere, Category = Default)
	UE::StateTree::EComparisonOperator Operator = UE::StateTree::EComparisonOperator::Equal;

	// The angle to compare against, in degrees.
	UPROPERTY(EditAnywhere, Category = Default)
	FBindableDouble CompareAngleDegrees;

	// Slack allowed on the comparison, in degrees. Equal passes when the measured angle
	// lands within this much of Compare Angle Degrees.
	UPROPERTY(EditAnywhere, Category = Default, Meta = (ClampMin = "0.0"))
	double AngleToleranceDegrees = 1.0;
};

} // namespace UE::UAF::StateTree
