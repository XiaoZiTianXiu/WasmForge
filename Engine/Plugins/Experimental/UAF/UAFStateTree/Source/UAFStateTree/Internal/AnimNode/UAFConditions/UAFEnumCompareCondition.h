// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AnimNode/UAFConditions/UAFVariableConditionBase.h"
#include "BindableValue/UAFBindableTypes.h"

#include "UAFEnumCompareCondition.generated.h"

namespace UE::UAF::StateTree
{

// Compares a bindable enum value against a constant or bound value.
USTRUCT(MinimalAPI, DisplayName = "UAF Enum Compare", meta = (Category = "Animation"))
struct FUAFEnumCompareCondition : public FUAFVariableConditionBase
{
	GENERATED_BODY()

	FUAFEnumCompareCondition() = default;

	bool TestCondition_Internal(FUAFAssetInstance* Instance) const;
	UAFSTATETREE_API virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

#if WITH_EDITOR
	UAFSTATETREE_API virtual EDataValidationResult Compile(UE::StateTree::ICompileNodeContext& CompileContext) override;

	UAFSTATETREE_API virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView,
		const IStateTreeBindingLookup& BindingLookup,
		EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;

	// Keeps CompareValue.EnumClass in sync with Value.EnumClass when the user changes
	// the Value binding. Value is authoritative (RequireBinding); CompareValue is a
	// constant compared against it and must resolve to the same UEnum.
	UAFSTATETREE_API virtual void PostEditNodeChangeChainProperty(const FPropertyChangedChainEvent& PropertyChangedEvent,
		FStateTreeDataView InstanceDataView) override;
#endif

	UPROPERTY(EditAnywhere, Category = Default, meta = (RequireBinding))
	FBindableEnum Value;

	UPROPERTY(EditAnywhere, Category = Default)
	EUAFEqualityOperator Operator = EUAFEqualityOperator::Equal;

	UPROPERTY(EditAnywhere, Category = Default)
	FBindableEnum CompareValue;
};

} // namespace UE::UAF::StateTree
