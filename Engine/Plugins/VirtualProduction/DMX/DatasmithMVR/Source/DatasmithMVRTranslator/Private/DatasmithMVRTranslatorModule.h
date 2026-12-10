// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDatasmithMVRTranslatorModule.h"


class FDatasmithMVRTranslatorModule
	: public IDatasmithMVRTranslatorModule
{
public:
	//~ Begin IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~End IModuleInterface interface

	//~ Begin IDatasmithMVRNativeTanslator inteface
	virtual void SetDatasmithMVRNativeTanslatorEnabled(bool bEnabled) override;
	//~ End IDatasmithMVRNativeTranslator interface
};
