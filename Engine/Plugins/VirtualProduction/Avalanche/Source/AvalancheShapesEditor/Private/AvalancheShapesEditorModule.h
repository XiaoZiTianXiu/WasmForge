// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Containers/Array.h"
#include "Delegates/IDelegateInstance.h"
#include "Templates/SharedPointer.h"

class FComponentVisualizer;
class IAvalancheInteractiveToolsModule;

class FAvalancheShapesEditorModule : public IModuleInterface
{
	//~ Begin IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface interface

	TArray<TSharedPtr<FComponentVisualizer>> Visualizers;

	void RegisterVisualizers();

	FDelegateHandle TrackEditorHandle;
};
