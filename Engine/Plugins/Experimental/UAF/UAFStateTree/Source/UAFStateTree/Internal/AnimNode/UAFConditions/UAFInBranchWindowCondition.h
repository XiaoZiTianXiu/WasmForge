// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AnimNode/UAFConditions/UAFVariableConditionBase.h"
#include "GameplayTagContainer.h"
#include "Module/UAFNotifyDispatcherComponent.h"

#include "UAFInBranchWindowCondition.generated.h"

namespace UE::UAF::StateTree
{

// True while a branch window whose tag matches WindowTag is active.
USTRUCT(MinimalAPI, DisplayName = "In Branch Window", meta = (Category = "Animation"))
struct FUAFInBranchWindowCondition : public FUAFVariableConditionBase
{
	GENERATED_BODY()

	FUAFInBranchWindowCondition() = default;

	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

#if WITH_EDITOR
	virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView,
		const IStateTreeBindingLookup& BindingLookup,
		EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;
#endif

	// Window tag to look for. Matched hierarchically: a window tagged A.B.C satisfies a query for A.B.
	UPROPERTY(EditAnywhere, Category = Default)
	FGameplayTag WindowTag;

	// Which stored span sets to consult (both always include the current frame's active spans).
	UPROPERTY(EditAnywhere, Category = Default)
	ENotifyQueryMode Mode = ENotifyQueryMode::Predicted;
};

} // namespace UE::UAF::StateTree
