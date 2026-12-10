// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"

class FAssetTypeActions_InterchangeImportTestPlan;


#define INTERCHANGETESTEDITOR_MODULE_NAME TEXT("InterchangeTestEditor")

/**
 * Module for implementing the editor for Interchange automation tests
 */
class FInterchangeTestEditorModule : public IModuleInterface
{
public:
	static FInterchangeTestEditorModule& Get();
	static bool IsAvailable();

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	TSharedPtr<FAssetTypeActions_InterchangeImportTestPlan> AssetTypeActions;
};
