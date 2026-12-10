// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LiveLinkMasterLockitConnectionSettings.generated.h"

USTRUCT()
struct FLiveLinkMasterLockitConnectionSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Settings")
	FString IPAddress = TEXT("0.0.0.0");

	UPROPERTY(EditAnywhere, Category = "Settings")
	FName SubjectName = TEXT("MasterLockitDevice");
};
