// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FractureEnginePlugin.h"




class FFractureEnginePlugin : public IFractureEnginePlugin
{
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

IMPLEMENT_MODULE( FFractureEnginePlugin, FractureEngine )



void FFractureEnginePlugin::StartupModule()
{

}


void FFractureEnginePlugin::ShutdownModule()
{

}



