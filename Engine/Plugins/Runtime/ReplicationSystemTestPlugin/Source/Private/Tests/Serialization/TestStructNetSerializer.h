// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "UObject/ObjectMacros.h"
#include "TestStructNetSerializer.generated.h"

USTRUCT()
struct FStructMemberForStructNetSerializerTest
{
	GENERATED_BODY()
};

USTRUCT()
struct FStructForStructNetSerializerTest
{
	GENERATED_BODY()

	UPROPERTY()
	uint32 Member0;

	UPROPERTY()
	uint32 Member1;

	UPROPERTY()
	uint32 Member2;
};
