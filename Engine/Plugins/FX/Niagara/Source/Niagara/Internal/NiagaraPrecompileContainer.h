// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "NiagaraSystem.h"
#include "NiagaraScript.h"
#include "NiagaraPrecompileContainer.generated.h"


UCLASS(MinimalAPI)
class UNiagaraPrecompileContainer : public UObject
{
	GENERATED_UCLASS_BODY()

public:
	UPROPERTY()
	TArray<TObjectPtr<UNiagaraScript>> Scripts;

	UPROPERTY()
	TObjectPtr<UNiagaraSystem> System;
};
