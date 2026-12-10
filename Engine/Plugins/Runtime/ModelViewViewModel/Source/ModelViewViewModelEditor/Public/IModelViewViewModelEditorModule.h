// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Misc/NotNull.h"

class UObject;

class IModelViewViewModelEditorModule : public IModuleInterface
{
public:
	/**
	 * Pops open a new window with a standalone object editor in either read only or edit mode.
	 */
	virtual void OpenPopoutEditor(TNotNull<UObject*> InObject, bool bInReadyOnly = true) = 0;
};
