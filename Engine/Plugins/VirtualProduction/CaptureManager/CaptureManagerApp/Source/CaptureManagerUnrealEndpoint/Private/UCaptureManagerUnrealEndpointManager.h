// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/PimplPtr.h"

#include "UCaptureManagerUnrealEndpointManager.generated.h"

// This class wraps an underlying Unreal Endpoint Manager so that python and blueprints can make use of it.
UCLASS(BlueprintType)
class UCaptureManagerUnrealEndpointManager : public UObject
{
	GENERATED_BODY()

public:
	UCaptureManagerUnrealEndpointManager();
	~UCaptureManagerUnrealEndpointManager();

	// Starts the endpoint manager and the discovery of unreal endpoints.
	UFUNCTION(BlueprintCallable, Category = "LiveLinkHub|CaptureManager|UnrealEndpointManager")
	void Start();

	// Stops the endpoint manager.
	UFUNCTION(BlueprintCallable, Category = "LiveLinkHub|CaptureManager|UnrealEndpointManager")
	void Stop();

	// Waits for an endpoint with a particular host name to be discovered or a timeout is reached.
	// returns true if the host was found, false if the timeout was exceeded
	UFUNCTION(BlueprintCallable, Category = "LiveLinkHub|CaptureManager|UnrealEndpointManager")
	bool WaitForEndpointByHostName(const FString& InHostName, int32 InTimeoutMS);

private:
	struct FImpl;
	TPimplPtr<FImpl> Impl;
};
