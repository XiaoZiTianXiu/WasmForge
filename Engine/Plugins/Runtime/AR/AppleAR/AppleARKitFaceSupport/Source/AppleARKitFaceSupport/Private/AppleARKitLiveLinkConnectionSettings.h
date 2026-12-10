// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AppleARKitLiveLinkConnectionSettings.generated.h"

USTRUCT()
struct APPLEARKITFACESUPPORT_API FAppleARKitLiveLinkConnectionSettings
{
	GENERATED_BODY()

	/** The port to use when listening/sending LiveLink face blend shapes via the network */
	UPROPERTY(EditAnywhere, Category = "Connection Settings", meta = (ClampMin = "1", ClampMax = "32765"))
	int32 Port = 11111;
};
