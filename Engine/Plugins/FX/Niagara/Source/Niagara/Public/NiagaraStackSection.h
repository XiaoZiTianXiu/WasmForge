// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"
#include "UObject/ObjectMacros.h"

#include "NiagaraStackSection.generated.h"

/* Defines data for sections visible in the stack view. */
USTRUCT()
struct FNiagaraStackSection 
{
	GENERATED_BODY()

	FNiagaraStackSection()
		: bEnabled(true)
	{
	}

	UPROPERTY(EditAnywhere, Category=Section)
	FName SectionIdentifier;

	UPROPERTY(EditAnywhere, Category=Section)
	FText SectionDisplayName;

	UPROPERTY(EditAnywhere, Category=Section)
	TArray<FText> Categories;

	UPROPERTY()
	FText Tooltip;
	
	UPROPERTY(EditAnywhere, Category=Section)
	bool bEnabled;
};