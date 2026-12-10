// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AnimNode/UAFConditions/UAFVariableConditionBase.h"
#include "BindableValue/UAFBindableTypes.h"
#include "StateTreeTypes.h"

#include "UAFFloatCompareCondition.generated.h"

namespace UE::UAF::StateTree
{

// Compares a bindable double value against a constant or bound value.
// Type promotion handles float-to-double conversion automatically.
USTRUCT(MinimalAPI, DisplayName = "UAF Float Compare", meta = (Category = "Animation"))
struct FUAFFloatCompareCondition : public FUAFVariableConditionBase
{
	GENERATED_BODY()

	FUAFFloatCompareCondition() = default;

	bool TestCondition_Internal(FUAFAssetInstance* Instance) const;
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

#if WITH_EDITOR
	virtual EDataValidationResult Compile(UE::StateTree::ICompileNodeContext& CompileContext) override;

	virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView,
		const IStateTreeBindingLookup& BindingLookup,
		EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;
#endif

	UPROPERTY(EditAnywhere, Category = Default, meta = (RequireBinding))
	FBindableDouble Value;

	UPROPERTY(EditAnywhere, Category = Default)
	UE::StateTree::EComparisonOperator Operator = UE::StateTree::EComparisonOperator::Less;

	UPROPERTY(EditAnywhere, Category = Default)
	FBindableDouble CompareValue;

	// Tolerance for equality checks. When > 0, Equal means |Value - CompareValue| <= Tolerance.
	UPROPERTY(EditAnywhere, Category = Default, Meta = (ClampMin = "0.0"))
	double Tolerance = 0.001;
};

} // namespace UE::UAF::StateTree
