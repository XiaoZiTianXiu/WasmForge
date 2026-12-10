// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraDataChannelAssetFactoryNew.h"
#include "CoreMinimal.h"
#include "Misc/ConfigCacheIni.h"
#include "NiagaraSettings.h"
#include "NiagaraDataChannel.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraDataChannelAssetFactoryNew)

UNiagaraDataChannelAssetFactoryNew::UNiagaraDataChannelAssetFactoryNew(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UNiagaraDataChannelAsset::StaticClass();
	bEditAfterNew = true;
	bCreateNew = true;
}

UObject* UNiagaraDataChannelAssetFactoryNew::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	check(Class->IsChildOf(UNiagaraDataChannelAsset::StaticClass()));

	UNiagaraDataChannelAsset* NewChannel = NewObject<UNiagaraDataChannelAsset>(InParent, Class, Name, Flags | RF_Transactional);

	return NewChannel;
}

bool UNiagaraDataChannelAssetFactoryNew::CanCreateNew()const
{
	return INiagaraModule::DataChannelsEnabled();
}
