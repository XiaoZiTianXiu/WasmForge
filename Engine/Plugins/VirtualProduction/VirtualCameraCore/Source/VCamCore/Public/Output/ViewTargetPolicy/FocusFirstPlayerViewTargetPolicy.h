// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameplayViewTargetPolicy.h"
#include "FocusFirstPlayerViewTargetPolicy.generated.h"

/**
 * Chooses the first local player controller.
 */
UCLASS()
class VCAMCORE_API UFocusFirstPlayerViewTargetPolicy : public UGameplayViewTargetPolicy
{
	GENERATED_BODY()
public:

	//~ Begin UGameplayViewTargetPolicy Interface
	virtual TArray<APlayerController*> DeterminePlayerControllers_Implementation(const FDeterminePlayerControllersTargetPolicyParams& Params) override;
	//~ End UGameplayViewTargetPolicy Interface
};
