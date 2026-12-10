// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "JiraToken.generated.h"

USTRUCT()
struct FJiraToken
{
	GENERATED_BODY()

	UPROPERTY()
	FString Access_Token;
	UPROPERTY()
	int32 Expires_In = 0;
	UPROPERTY()
	FString Refresh_Token;
};
