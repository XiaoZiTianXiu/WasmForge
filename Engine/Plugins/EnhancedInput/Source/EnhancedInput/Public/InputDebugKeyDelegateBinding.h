// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/EngineBaseTypes.h"
#include "Engine/InputDelegateBinding.h"
#include "Framework/Commands/InputChord.h"
#include "InputDebugKeyDelegateBinding.generated.h"

#define UE_API ENHANCEDINPUT_API

class UInputComponent;

USTRUCT()
struct FBlueprintInputDebugKeyDelegateBinding
{
	GENERATED_BODY()

	UPROPERTY()
	FInputChord InputChord;

	UPROPERTY()
	TEnumAsByte<EInputEvent> InputKeyEvent = IE_Pressed;

	UPROPERTY()
	FName FunctionNameToBind = NAME_None;

	UPROPERTY()
	bool bExecuteWhenPaused = false;

	// TODO: bConsumeInput?
};

UCLASS(MinimalAPI)
class UInputDebugKeyDelegateBinding : public UInputDelegateBinding
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TArray<FBlueprintInputDebugKeyDelegateBinding> InputDebugKeyDelegateBindings;

	//~ Begin UInputDelegateBinding Interface
	UE_API virtual void BindToInputComponent(UInputComponent* InputComponent, UObject* ObjectToBindTo) const override;
	//~ End UInputDelegateBinding Interface
};

#undef UE_API
