// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraEffectTypeFactoryNew.h"
#include "CoreMinimal.h"
#include "Misc/ConfigCacheIni.h"
#include "NiagaraSettings.h"
#include "NiagaraEffectType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraEffectTypeFactoryNew)

#define LOCTEXT_NAMESPACE "NiagaraEffectTypeFactory"

UNiagaraEffectTypeFactoryNew::UNiagaraEffectTypeFactoryNew(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UNiagaraEffectType::StaticClass();
	bCreateNew = false;
	bEditAfterNew = true;
	bCreateNew = true;
}

UObject* UNiagaraEffectTypeFactoryNew::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	check(Class->IsChildOf(UNiagaraEffectType::StaticClass()));

	UNiagaraEffectType* NewEffectType = NewObject<UNiagaraEffectType>(InParent, Class, Name, Flags | RF_Transactional);

	return NewEffectType;
}

#undef LOCTEXT_NAMESPACE
