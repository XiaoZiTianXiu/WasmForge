// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Blueprints/IPFMExporterBlueprintAPI.h"
#include "PFMExporterBlueprintLib.generated.h"

/**
 * Blueprint API function library
 */
UCLASS()
class UPFMExporterBlueprintLib
	: public UBlueprintFunctionLibrary
{
	GENERATED_UCLASS_BODY()

public:
	/** Return Display Cluster API interface. */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "PFMExporter Module API"), Category = "nDisplay")
	static void GetAPI(TScriptInterface<IPFMExporterBlueprintAPI>& OutAPI);
};
