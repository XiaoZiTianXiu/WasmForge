// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPath.h"

#include "MTFProjectSettings.generated.h"

UCLASS(MinimalAPI, Config = Game, DefaultConfig, DisplayName = "Modular Test Framework")
class UModularTestFrameworkProjectSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category = "Defaults", meta = (AllowedClasses = "/Script/Engine.World"))
	FSoftObjectPath DefaultMap;

	UPROPERTY(Config, EditAnywhere, Category = "Defaults", meta = (MetaClass = "/Script/Engine.GameModeBase"))
	FSoftClassPath DefaultGameMode;

	UPROPERTY(Config, EditAnywhere, Category = "Workers")
	FString ServerWorkerExtraArgs;

	virtual FName GetCategoryName() const override { return FName("Game"); }
};
