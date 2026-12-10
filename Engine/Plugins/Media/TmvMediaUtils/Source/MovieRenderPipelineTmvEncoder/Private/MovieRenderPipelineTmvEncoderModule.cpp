// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"

class FMovieRenderPipelineTmvEncoderModule : public IModuleInterface
{
public:
	/*~ Begin IModuleInterface interface */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	/*~ End IModuleInterface interface */
};

void FMovieRenderPipelineTmvEncoderModule::StartupModule()
{
}

void FMovieRenderPipelineTmvEncoderModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FMovieRenderPipelineTmvEncoderModule, MovieRenderPipelineTmvEncoder)