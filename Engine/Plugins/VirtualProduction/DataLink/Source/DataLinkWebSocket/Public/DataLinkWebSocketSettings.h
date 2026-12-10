// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "DataLinkWebSocketSettings.generated.h"

#define UE_API DATALINKWEBSOCKET_API

USTRUCT(BlueprintType)
struct FDataLinkWebSocketSettings
{
	GENERATED_BODY()

	/** Resets all the settings */
	UE_API void Reset();

	/** Returns true if the settings matches the given other settings */
	UE_API bool Equals(const FDataLinkWebSocketSettings& InOther) const;

	/** URL to connect to where the web socket server will respond */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Data Link Web Sockets")
	FString URL;

	/** List of the protocols to use with the connection */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Data Link Web Sockets")
	TArray<FString> Protocols;

	/** The upgrade headers to send with the upgrade request */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Data Link Web Sockets")
	TMap<FString, FString> UpgradeHeaders;
};

#undef UE_API
