// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Delegates/Delegate.h"

class FMetaHumanCharacterPaletteEditorModule : public IModuleInterface
{
public:

	static FMetaHumanCharacterPaletteEditorModule& GetChecked();

	// Begin IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	// End IModuleInterface interface

	DECLARE_EVENT_OneParam(FMetaHumanCharacterPaletteEditorModule, FOnRegisterLayoutExtensions, class FLayoutExtender&);
	FOnRegisterLayoutExtensions& OnRegisterLayoutExtensions()
	{
		return RegisterLayoutExtensions;
	}

private:
	FOnRegisterLayoutExtensions RegisterLayoutExtensions;
	FDelegateHandle CanCloseEditorHandle;
};