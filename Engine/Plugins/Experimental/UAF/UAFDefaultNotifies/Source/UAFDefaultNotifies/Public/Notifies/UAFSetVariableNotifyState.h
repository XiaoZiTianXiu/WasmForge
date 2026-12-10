// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Notify/UAFAnimNotify.h"
#include "StructUtils/PropertyBag.h"
#include "Variables/AnimNextVariableReference.h"
#include "UAFSetVariableNotifyState.generated.h"

#define UE_API UAFDEFAULTNOTIFIES_API

/** Immediate notify that writes a shared variable at span begin, restors to the asset default at span end. */
UCLASS(MinimalAPI, Blueprintable, Const, hidecategories=Object, collapsecategories, meta=(DisplayName="UAF Set Variable Immediate"))
class UUAFSetVariableNotifyState : public UUAFAnimNotifyState
{
	GENERATED_BODY()

public:
	UE_API UUAFSetVariableNotifyState(const FObjectInitializer& ObjectInitializer);

	// Timeline label is the variable name (falls back to the base handler-name label).
	UE_API virtual FString GetNotifyName_Implementation() const override;

#if WITH_EDITOR
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	// The variable written for the duration of this span.
	UPROPERTY(EditAnywhere, Category="Set Variable")
	FAnimNextVariableReference Variable;

	// The value written at span begin. Holds a single property matching Variable's type.
	UPROPERTY(EditAnywhere, Category="Set Variable", meta=(FixedLayout, ShowOnlyInnerProperties))
	FInstancedPropertyBag Value;
};

#undef UE_API
