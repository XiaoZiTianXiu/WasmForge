// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/IDelegateInstance.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointerFwd.h"

class FComponentVisualizer;
class IAvalancheInteractiveToolsModule;

class FAvalancheEffectorsEditorModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface interface

private:
	void PostEngineInit();

	void RegisterComponentVisualizers();

	void RegisterOutlinerItems();
	void UnregisterOutlinerItems();

	TArray<TSharedPtr<FComponentVisualizer>> Visualizers;

	FDelegateHandle OutlinerContextClonerDelegateHandle;
	FDelegateHandle OutlinerContextEffectorDelegateHandle;
};
