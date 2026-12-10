// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Exporters/Exporter.h"
#include "AvaRundownExporter.generated.h"

UCLASS()
class UAvaRundownExporter : public UExporter
{
	GENERATED_BODY()

public:
	UAvaRundownExporter();
	
	//~ Begin UExporter Interface
	virtual bool ExportText(const FExportObjectInnerContext* InContext, UObject* InObject, const TCHAR* InType, FOutputDevice& InAr, FFeedbackContext* InWarn, uint32 InPortFlags) override;
	//~ End UExporter Interface
};