// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

/** Log category for the WaterAdvanced editor-only tooling (shallow-water input painting). */
DECLARE_LOG_CATEGORY_EXTERN(LogWaterAdvancedEditor, Log, All);

class FWaterAdvancedEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
