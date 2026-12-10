// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAvaEditorCoreModule.h"

class FAvaEditorCoreModule : public IAvaEditorCoreModule
{
public:
	//~ Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface

	//~ Begin IAvaEditorCoreModule
	virtual FOnExtendEditorToolbar& GetOnExtendEditorToolbar();
	//~ End IAvaEditorCoreModule

private:
	FOnExtendEditorToolbar OnExtendEditorToolbar;
};
