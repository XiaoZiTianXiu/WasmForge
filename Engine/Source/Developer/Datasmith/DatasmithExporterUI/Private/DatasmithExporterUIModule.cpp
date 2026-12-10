// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DatasmithExporterUIModule.h"

#include "DatasmithExporterManager.h"
#include "DirectLinkUI.h"

#include <atomic>

IMPLEMENT_MODULE( FDatasmithExporterUIModule, DatasmithExporterUI );

std::atomic<class FDatasmithExporterUIModule*> GExporterUIModule(nullptr);

IDatasmithExporterUIModule* IDatasmithExporterUIModule::Get()
{
	return GExporterUIModule;
}

void FDatasmithExporterUIModule::StartupModule()
{
	GExporterUIModule = this;

#if IS_PROGRAM
	if ( FDatasmithExporterManager::WasInitializedWithMessaging() )
	{
		DirectLinkUI = MakeUnique<FDirectLinkUI>();
	}
#endif
}

IDirectLinkUI* FDatasmithExporterUIModule::GetDirectLinkExporterUI() const
{
	return DirectLinkUI.Get();
}

