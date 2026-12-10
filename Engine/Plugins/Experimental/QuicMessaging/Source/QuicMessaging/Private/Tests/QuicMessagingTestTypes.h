// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IMessageContext.h"
#include "QuicMessagingTestTypes.generated.h"


USTRUCT()
struct FQuicMockMessage
{

	GENERATED_BODY()

	UPROPERTY(meta = (IgnoreForMemberInitializationTest))
	TArray<uint8> Data;

	FQuicMockMessage()
	{
		Data.AddUninitialized(64);
	}

	FQuicMockMessage(int32 DataSize)
	{
		Data.AddUninitialized(DataSize);
	}

};
