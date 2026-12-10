// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlanarCutPlugin.h"



DEFINE_LOG_CATEGORY(LogPlanarCut);


class FPlanarCutPlugin : public IPlanarCutPlugin
{
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

IMPLEMENT_MODULE( FPlanarCutPlugin, PlanarCut )



void FPlanarCutPlugin::StartupModule()
{
	
}


void FPlanarCutPlugin::ShutdownModule()
{
	
}



