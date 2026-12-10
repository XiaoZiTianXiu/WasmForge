// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class IUsdExporterModule : public IModuleInterface
{
public:
	static void HashEditorSelection(FSHA1& HashToUpdate);

	/** Checks whether we can create a USD Layer with "TargetFilePath" as identifier and export to it */
	static bool CanExportToLayer(const FString& TargetFilePath);
};
