// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Notify/UAFAnimNotify.h"
#include "UAFBranchWindowNotifyState.generated.h"

#define UE_API UAFDEFAULTNOTIFIES_API

// Span of time associated iwth a gameplay tag. Used to drive conditions in animation transition logic.
UCLASS(MinimalAPI, Blueprintable, Const, hidecategories=Object, collapsecategories, meta=(DisplayName="UAF Branch Window"))
class UUAFBranchWindowNotifyState : public UUAFAnimNotifyState
{
	GENERATED_BODY()

public:
	UE_API UUAFBranchWindowNotifyState(const FObjectInitializer& ObjectInitializer);

	// Timeline label is the window tag (falls back to the base handler-name label).
	UE_API virtual FString GetNotifyName_Implementation() const override;

	// Gameplay tag identifying this window. Branch-window conditions match against it hierarchically.
	// @TODO meet with UX / PM to create custom UI for branch windows & decide if we want a custom tag selection UX.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Branch Window")
	FGameplayTag WindowTag;
};

#undef UE_API
