// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DisplayClusterConfigurationVersionCheckerTypes.generated.h"


// "Version" property
USTRUCT()
struct FDisplayClusterConfigurationVersion
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FString Version;
};

// The main JSON container
USTRUCT()
struct FDisplayClusterConfigurationVersionContainer
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FDisplayClusterConfigurationVersion nDisplay;
};
