// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "XRScribeDeveloperSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(XRScribeDeveloperSettings)

UXRScribeDeveloperSettings::UXRScribeDeveloperSettings(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
}

FName UXRScribeDeveloperSettings::GetCategoryName() const
{
	return FName(TEXT("Plugins"));
}