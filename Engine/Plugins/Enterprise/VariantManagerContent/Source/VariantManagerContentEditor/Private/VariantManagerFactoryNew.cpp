// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VariantManagerFactoryNew.h"

#include "LevelVariantSets.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VariantManagerFactoryNew)

UVariantManagerFactoryNew::UVariantManagerFactoryNew(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = ULevelVariantSets::StaticClass();
}

UObject* UVariantManagerFactoryNew::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	ULevelVariantSets* VariantSets = NewObject<ULevelVariantSets>(InParent, Name, Flags|RF_Transactional);

	return VariantSets;
}

bool UVariantManagerFactoryNew::ShouldShowInNewMenu() const
{
	return true;
}
