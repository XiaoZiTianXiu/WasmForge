// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "LocalizableMessage.h"

#include "LocalizableMessageBaseParameters.generated.h"

USTRUCT()
struct FLocalizableMessageParameterInt
{
	GENERATED_BODY()

public:

	UPROPERTY()
	int64 Value = 0;
};

USTRUCT()
struct FLocalizableMessageParameterFloat
{
	GENERATED_BODY()

public:

	UPROPERTY()
	double Value = 0;
};

USTRUCT()
struct FLocalizableMessageParameterString
{
	GENERATED_BODY()

public:

	UPROPERTY()
	FString Value;
};

USTRUCT()
struct FLocalizableMessageParameterMessage
{
	GENERATED_BODY()

public:

	UPROPERTY()
	FLocalizableMessage Value;
};