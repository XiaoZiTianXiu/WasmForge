// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Voronoi/VoronoiPlugin.h"

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"




class FVoronoiPlugin : public IVoronoiPlugin
{
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

IMPLEMENT_MODULE( FVoronoiPlugin, Voronoi )

void FVoronoiPlugin::StartupModule()
{
	
}


void FVoronoiPlugin::ShutdownModule()
{
	
}



