// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Exporters/Exporter.h"

#include "StaticMeshExporterUSD.generated.h"

UCLASS()
class UStaticMeshExporterUsd : public UExporter
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "USD")
	static bool IsUsdAvailable();

public:
	UStaticMeshExporterUsd();

	//~ Begin UExporter Interface
	virtual bool ExportBinary(UObject* Object, const TCHAR* Type, FArchive& Ar, FFeedbackContext* Warn, int32 FileIndex = 0, uint32 PortFlags = 0)
		override;
	//~ End UExporter Interface
};
