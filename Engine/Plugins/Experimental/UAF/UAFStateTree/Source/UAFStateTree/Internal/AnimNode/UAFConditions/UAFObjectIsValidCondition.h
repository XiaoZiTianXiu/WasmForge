// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AnimNode/UAFConditions/UAFVariableConditionBase.h"
#include "BindableValue/UAFBindableTypes.h"

#include "UAFObjectIsValidCondition.generated.h"

namespace UE::UAF::StateTree
{

// Checks whether a bindable object reference is valid (non-null).
// When Operator is NotEqual, checks for null instead.
USTRUCT(MinimalAPI, DisplayName = "UAF Object Is Valid", meta = (Category = "Animation"))
struct FUAFObjectIsValidCondition : public FUAFVariableConditionBase
{
	GENERATED_BODY()

	FUAFObjectIsValidCondition() = default;

	bool TestCondition_Internal(FUAFAssetInstance* Instance) const;
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

#if WITH_EDITOR
	virtual EDataValidationResult Compile(UE::StateTree::ICompileNodeContext& CompileContext) override;

	virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView,
		const IStateTreeBindingLookup& BindingLookup,
		EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;
#endif

	UPROPERTY(EditAnywhere, Category = Default, meta = (RequireBinding))
	FBindableObject Value;

	UPROPERTY(EditAnywhere, Category = Default)
	EUAFEqualityOperator Operator = EUAFEqualityOperator::Equal;
};

} // namespace UE::UAF::StateTree
