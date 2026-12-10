// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CommonGenericInputActionDataTableFactory.h"
#include "Input/CommonGenericInputActionDataTable.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CommonGenericInputActionDataTableFactory)

UCommonGenericInputActionDataTableFactory::UCommonGenericInputActionDataTableFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UCommonGenericInputActionDataTable::StaticClass();
}

UObject* UCommonGenericInputActionDataTableFactory::FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	check(Class && Class->IsChildOf(UCommonGenericInputActionDataTable::StaticClass()));
	return NewObject<UCommonGenericInputActionDataTable>(Parent, Class, Name, Flags);
}

