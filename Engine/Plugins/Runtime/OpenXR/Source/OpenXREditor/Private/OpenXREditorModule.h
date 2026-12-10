// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IOpenXREditorModule.h"
#include "Modules/ModuleInterface.h"

#define OPENXR_EDITOR_MODULE_NAME "OpenXREditor"

class FOpenXREditorModule : public IOpenXREditorModule
{
public:
	FOpenXREditorModule() {};

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
