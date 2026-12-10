// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindFactory.h"
#include "DynamicWindData.h"

UDynamicWindDataFactory::UDynamicWindDataFactory(const FObjectInitializer& ObjectInitializer)
: Super(ObjectInitializer)
{
	SupportedClass = UDynamicWindData::StaticClass();
	ProviderDataClass = UDynamicWindData::StaticClass();
}

bool UDynamicWindDataFactory::ConfigureProperties()
{
	return true;
}
