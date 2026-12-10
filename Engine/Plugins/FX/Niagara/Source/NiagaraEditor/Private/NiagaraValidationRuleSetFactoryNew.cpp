// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraValidationRuleSetFactoryNew.h"
#include "NiagaraValidationRuleSet.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraValidationRuleSetFactoryNew)

UNiagaraValidationRuleSetFactoryNew::UNiagaraValidationRuleSetFactoryNew(const FObjectInitializer& ObjectInitializer)
{
	SupportedClass = UNiagaraValidationRuleSet::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

bool UNiagaraValidationRuleSetFactoryNew::ShouldShowInNewMenu() const
{
	return true;
}

UObject* UNiagaraValidationRuleSetFactoryNew::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UNiagaraValidationRuleSet>(InParent, InClass, InName, Flags);
}

