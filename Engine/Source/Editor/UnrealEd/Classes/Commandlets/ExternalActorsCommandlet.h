// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Commandlets/Commandlet.h"
#include "PackageSourceControlHelper.h"
#include "ExternalActorsCommandlet.generated.h"

UCLASS(MinimalAPI)
class UExternalActorsCommandlet : public UCommandlet
{
	GENERATED_UCLASS_BODY()

public:
	//~ Begin UCommandlet Interface
	UNREALED_API virtual int32 Main(const FString& Params) override;
	//~ End UCommandlet Interface

protected:
	UNREALED_API UWorld* LoadWorld(const FString& LevelToLoad);

	UPROPERTY()
	bool bRepair;

	UPROPERTY()
	bool bDisable;

	UPROPERTY()
	bool bEnable;

	UPROPERTY()
	bool bForce;

	UPROPERTY()
	bool bReport;

	UPROPERTY()
	bool bListMaps;

	UPROPERTY()
	FString MapListFile;

	UPROPERTY()
	FString DumpCSVFile;
};
