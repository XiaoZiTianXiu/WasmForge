// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/IDelegateInstance.h"
#include "Modules/ModuleInterface.h"

class FAvaModifiersEditorModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface
    virtual void StartupModule() override;	
	virtual void ShutdownModule() override;
	//~ End IModuleInterface
	
private:
	void RegisterOutlinerItems();
	void UnregisterOutlinerItems();
	
	FDelegateHandle OutlinerProxiesExtensionDelegateHandle;
	FDelegateHandle OutlinerContextDelegateHandle;
	FDelegateHandle OutlinerDropHandlerDelegateHandle;
};