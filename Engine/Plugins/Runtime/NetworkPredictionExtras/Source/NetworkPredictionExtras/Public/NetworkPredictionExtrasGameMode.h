// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "GameFramework/GameMode.h"
#include "Engine/Engine.h"
#include "NetworkPredictionExtrasGameMode.generated.h"

UCLASS(BlueprintType)
class ANetworkPredictionExtrasGameMode : public AGameMode
{
	GENERATED_BODY()

	ANetworkPredictionExtrasGameMode(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual bool AllowCheats(APlayerController* P) override { return true; }
};