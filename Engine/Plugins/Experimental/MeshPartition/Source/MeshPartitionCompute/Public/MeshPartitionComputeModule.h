// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

//~ Note: We use this separate module to keep the shaders in a Runtime and PostConfigInit module, despite them
//~  only being used in MegaMeshEditor, because when launching a standalone build from editor with
//~  PCGMegaMeshInterop module (which conditionally includes MegaMeshEditor), the editor module seems
//~  to not load in PostConfigInit even if that is specified as its loading phase...
class FMegaMeshComputeModule : public IModuleInterface
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
