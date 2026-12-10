// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Commandlets/UnrealPakCommandlet.h"
#include "PakFileUtilities.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UnrealPakCommandlet)

UUnrealPakCommandlet::UUnrealPakCommandlet(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

int32 UUnrealPakCommandlet::Main(const FString& Params)
{
	return ExecuteUnrealPak(*Params)? 0 : 1;
}
