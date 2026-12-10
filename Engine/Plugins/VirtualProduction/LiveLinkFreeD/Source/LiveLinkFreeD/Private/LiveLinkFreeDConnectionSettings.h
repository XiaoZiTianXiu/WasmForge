// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LiveLinkFreeDConnectionSettings.generated.h"

USTRUCT()
struct LIVELINKFREED_API FLiveLinkFreeDConnectionSettings
{
	GENERATED_BODY()

public:

	/**
	 * Local interface IP address.
	 * 0.0.0.0 (INADDR_ANY) binds to all local network interfaces.
	 */
	UPROPERTY(EditAnywhere, Category = "Connection Settings", meta = (DisplayName = "Local IP Address"))
	FString IPAddress = TEXT("0.0.0.0");

	/** UDP port number */
	UPROPERTY(EditAnywhere, Category = "Connection Settings", meta = (DisplayName = "UDP Port Number"))
	uint16 UDPPortNumber = 40000;

	/** Custom subject name (if empty, defaults to "Camera <Camera ID>") */
	UPROPERTY(EditAnywhere, Category = "Connection Settings", meta = (DisplayName = "Subject Name"))
	FString SubjectName = TEXT("");
};
