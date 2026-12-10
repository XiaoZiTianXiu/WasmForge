// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AnimNode/UAFConditions/UAFVariableConditionBase.h"
#include "BindableValue/UAFBindableTypes.h"

#include "UAFTransformThresholdCondition.generated.h"

namespace UE::UAF::StateTree
{

// Checks whether a bindable transform is within threshold of a compare value (location and rotation).
USTRUCT(MinimalAPI, DisplayName = "UAF Transform Threshold", meta = (Category = "Animation"))
struct FUAFTransformThresholdCondition : public FUAFVariableConditionBase
{
	GENERATED_BODY()

	FUAFTransformThresholdCondition() = default;

	bool TestCondition_Internal(FUAFAssetInstance* Instance) const;
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

#if WITH_EDITOR
	virtual EDataValidationResult Compile(UE::StateTree::ICompileNodeContext& CompileContext) override;

	virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView,
		const IStateTreeBindingLookup& BindingLookup,
		EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;
#endif

	UPROPERTY(EditAnywhere, Category = Default, meta = (RequireBinding))
	FBindableTransform Value;

	UPROPERTY(EditAnywhere, Category = Default)
	EUAFEqualityOperator Operator = EUAFEqualityOperator::Equal;

	UPROPERTY(EditAnywhere, Category = Default)
	FBindableTransform CompareValue;

	UPROPERTY(EditAnywhere, Category = Default, Meta = (ClampMin = "0.0"))
	double LocationTolerance = 1.0;

	// Maximum angular difference in degrees for the rotation component.
	UPROPERTY(EditAnywhere, Category = Default, Meta = (ClampMin = "0.0"))
	double AngleToleranceDegrees = 1.0;
};

} // namespace UE::UAF::StateTree
