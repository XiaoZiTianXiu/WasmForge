// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestBeaconClient.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TestBeaconClient)

ATestBeaconClient::ATestBeaconClient(const FObjectInitializer& ObjectInitializer) :
	Super(ObjectInitializer)
{
}

void ATestBeaconClient::OnFailure()
{
#if !UE_BUILD_SHIPPING
	UE_LOGF(LogBeacon, Verbose, "Test beacon connection failure, handling connection timeout.");
#endif
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	Super::OnFailure();
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

/// @cond DOXYGEN_WARNINGS

void ATestBeaconClient::ClientPing_Implementation()
{
#if !UE_BUILD_SHIPPING
	UE_LOGF(LogBeacon, Log, "Ping");
	ServerPong();
#endif
}

bool ATestBeaconClient::ServerPong_Validate()
{
#if !UE_BUILD_SHIPPING
	return true;
#else
	return false;
#endif
}

void ATestBeaconClient::ServerPong_Implementation()
{
#if !UE_BUILD_SHIPPING
	UE_LOGF(LogBeacon, Log, "Pong");
	ClientPing();
#endif
}

/// @endcond
