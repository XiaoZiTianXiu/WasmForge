// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Engine/DynamicBlueprintBinding.h"
#include "Blueprint/UserWidget.h"
#include "WidgetAnimationDelegateBinding.generated.h"

class UUserWidget;

USTRUCT()
struct FBlueprintWidgetAnimationDelegateBinding
{
	GENERATED_USTRUCT_BODY()

	UPROPERTY()
	EWidgetAnimationEvent Action;

	UPROPERTY()
	FName AnimationToBind;

	UPROPERTY()
	FName FunctionNameToBind;

	UPROPERTY()
	FName UserTag;

	FBlueprintWidgetAnimationDelegateBinding()
		: Action(EWidgetAnimationEvent::Started)
		, AnimationToBind(NAME_None)
		, FunctionNameToBind(NAME_None)
		, UserTag(NAME_None)
	{
	}
};

UCLASS(MinimalAPI)
class UWidgetAnimationDelegateBinding : public UDynamicBlueprintBinding
{
	GENERATED_UCLASS_BODY()

	UPROPERTY()
	TArray<FBlueprintWidgetAnimationDelegateBinding> WidgetAnimationDelegateBindings;

	UMG_API virtual void BindDynamicDelegates(UObject* InInstance) const override;
};
