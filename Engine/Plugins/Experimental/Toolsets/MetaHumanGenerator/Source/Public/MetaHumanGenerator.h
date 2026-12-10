// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "UObject/Object.h"

DECLARE_LOG_CATEGORY_EXTERN(LogMetaHumanGenerator, Log, All);

#include "MetaHumanGenerator.generated.h"

class UMetaHumanCharacter;

class FMetaHumanGeneratorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

UCLASS()
class METAHUMANGENERATOR_API UMetaHumanGeneratorSubsystemWrapper : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "MetaHumanGenerator")
	static void ResetNeckToBody(UMetaHumanCharacter* InCharacter);

private:
	UFUNCTION(BlueprintCallable, Category = "MetaHumanGenerator")
	static bool IsOptionalContentInstalled();
};
