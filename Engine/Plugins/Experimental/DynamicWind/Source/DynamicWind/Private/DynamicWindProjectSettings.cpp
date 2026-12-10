// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindProjectSettings.h"

UDynamicWindProjectSettings::UDynamicWindProjectSettings(const FObjectInitializer& Initializer) :
	Super(Initializer)
{
	const FName DynamicWindName = TEXT("DynamicWind");
	static const FName PluginsName = TEXT("Plugins");

	SectionName = DynamicWindName;
	CategoryName = PluginsName;
}