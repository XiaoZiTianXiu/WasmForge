// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "MetaHumanMassGameModePerf.generated.h"

class AMassSpawner;

/**
 * Game mode that is used for MetaHuman Mass Crowd testing.
 */
UCLASS()
class AMetaHumanMassGameModePerf : public AGameModeBase
{
	GENERATED_BODY()
	
public:
	AMetaHumanMassGameModePerf();

	//~ Begin AActor interface
	virtual void BeginPlay() override;
	//~ End AActor interface

protected:
	UFUNCTION()
	void OnSpawnCompleted();

	FVector LastTargetLocation;
};
