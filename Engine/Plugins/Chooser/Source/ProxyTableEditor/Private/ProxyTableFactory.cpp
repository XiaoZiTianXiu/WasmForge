// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ProxyTableFactory.h"
#include "ProxyTable.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProxyTableFactory)

UProxyTableFactory::UProxyTableFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UProxyTable::StaticClass();
}

bool UProxyTableFactory::ConfigureProperties()
{
	return true;
}

UObject* UProxyTableFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn, FName CallingContext)
{
	return NewObject<UProxyTable>(InParent, Class, Name, Flags | RF_Public | RF_Standalone | RF_Transactional | RF_LoadCompleted);
}
