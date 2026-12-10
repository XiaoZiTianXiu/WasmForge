// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "GameFramework/GameMode.h"
#include "Engine/Engine.h"
#include "MoverExamplesGameMode.generated.h"

class APlayerStart;

UCLASS(BlueprintType)
class AMoverExamplesGameMode : public AGameMode
{
	GENERATED_BODY()

	AMoverExamplesGameMode(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual bool AllowCheats(APlayerController* P) override { return true; }

	/** select best spawn point for player */
	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;

private:
	bool CanPlayerPawnFit(const APlayerStart* SpawnPoint, const AController* Player) const;
};