// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

//~=============================================================================
// ExporterFBX
//~=============================================================================

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"
#include "Exporters/Exporter.h"
#include "ExporterFbx.generated.h"

class UFbxExportOption;

UCLASS()
class UExporterFBX : public UExporter
{
public:
	GENERATED_BODY()

	class UFbxExportOption* GetAutomatedExportOptionsFbx();
};

