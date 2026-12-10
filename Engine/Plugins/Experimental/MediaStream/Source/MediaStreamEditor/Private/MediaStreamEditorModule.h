// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

#include "Delegates/IDelegateInstance.h"
#include "Templates/SharedPointer.h"

class FMediaStreamObjectSchema;

/**
 * Media Stream Editor - Content/type agnostic chainable media proxy with media player integration.
 */
class FMediaStreamEditorModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface

protected:
	TSharedPtr<FMediaStreamObjectSchema> MediaStreamObjectSchema;
};
