// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ContextualAnimFactory.h"
#include "ContextualAnimSceneAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ContextualAnimFactory)

#define LOCTEXT_NAMESPACE "ContextualAnimFactory"

UContextualAnimFactory::UContextualAnimFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UContextualAnimSceneAsset::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

bool UContextualAnimFactory::CanCreateNew() const
{
	return true;
}

UObject* UContextualAnimFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UObject>(InParent, Class, Name, Flags | RF_Transactional);
}

#undef LOCTEXT_NAMESPACE

