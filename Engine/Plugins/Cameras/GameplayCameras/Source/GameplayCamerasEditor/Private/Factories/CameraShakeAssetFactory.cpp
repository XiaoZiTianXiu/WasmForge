// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factories/CameraShakeAssetFactory.h"

#include "Core/CameraShakeAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CameraShakeAssetFactory)

#define LOCTEXT_NAMESPACE "CameraShakeAssetFactory"

UCameraShakeAssetFactory::UCameraShakeAssetFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UCameraShakeAsset::StaticClass();
}

UObject* UCameraShakeAssetFactory::FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UCameraShakeAsset* NewCameraShake = NewObject<UCameraShakeAsset>(Parent, Class, Name, Flags | RF_Transactional);
	return NewCameraShake;
}

bool UCameraShakeAssetFactory::ConfigureProperties()
{
	return true;
}

bool UCameraShakeAssetFactory::ShouldShowInNewMenu() const
{
	return true;
}

#undef LOCTEXT_NAMESPACE


