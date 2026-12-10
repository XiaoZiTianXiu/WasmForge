// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma  once

#include "Modules/ModuleInterface.h"

#define UE_API MASSGAMEPLAYEDITOR_API

/**
* The public interface to this module
*/
class FMassGameplayEditorModule : public IModuleInterface
{
public:
	UE_API virtual void StartupModule() override;
	UE_API virtual void ShutdownModule() override;

protected:
	UE_API void RegisterSectionMappings();
};

#undef UE_API
