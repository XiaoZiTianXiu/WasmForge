// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Containers/Array.h"
#include "UObject/NameTypes.h"

class FActorModifierCoreEditorModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface

protected:
	void RegisterDetailCustomizations();
	void UnregisterDetailCustomizations();

	void RegisterBlueprintCustomizations();

	TArray<FName> CustomizationNames;
};