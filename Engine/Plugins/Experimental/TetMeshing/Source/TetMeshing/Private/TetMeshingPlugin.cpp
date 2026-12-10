// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TetMeshingPlugin.h"

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"


DEFINE_LOG_CATEGORY(LogTetMeshing);


class FTetMeshingPlugin : public ITetMeshingPlugin
{
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

IMPLEMENT_MODULE( FTetMeshingPlugin, TetMeshing )



void FTetMeshingPlugin::StartupModule()
{
	
}


void FTetMeshingPlugin::ShutdownModule()
{
	
}



