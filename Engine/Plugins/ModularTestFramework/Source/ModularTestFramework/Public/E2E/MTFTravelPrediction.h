// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Math/NumericLimits.h"

namespace UE::MTF::E2E
{
	// Single parse shared by the worker's travel decision and the pool's travel prediction; two copies drifting by one rule would leave clients connected under a traveling server.
	MODULARTESTFRAMEWORK_API void ParseServerMapURL(const FString& MapURL, FString& OutShortMapName, FString& OutGameModePath);

	// Value-shaped snapshot of the server's advertised state so the prediction is unit-testable without a wire session. Defaults read as unknown, which the prediction treats as will-travel.
	struct FMTFServerTravelPredictionInputs
	{
		bool bHasWireSession = false;
		// Not advertised worker state: mirrors the flag the predicted Configure will carry.
		bool bRecycleSessionInPlace = false;
		bool bSessionEmptied = false;
		double SecondsSinceAdvertisement = TNumericLimits<double>::Max();
		bool bSettled = false;
		bool bHasCurrentWorld = false;
		FString CurrentMapName;
		FString CurrentGameModePath;
	};

	// True when the worker receiving a Configure for ServerMapURL would ServerTravel. Every uncertainty path returns true: clients must only stay connected when the server provably will not travel.
	MODULARTESTFRAMEWORK_API bool WillServerTravelForConfigure(const FMTFServerTravelPredictionInputs& Inputs, const FString& ServerMapURL);
}
