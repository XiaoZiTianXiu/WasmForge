// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryCacheModule.h"
#include "CodecV1.h"
#if WITH_EDITOR
#include "GeometryCacheEdModule.h"
#endif // WITH_EDITOR
#include "GeometryCacheStreamingManager.h"
#include "NiagaraGeometryCacheRendererProperties.h"

IMPLEMENT_MODULE(FGeometryCacheModule, GeometryCache)

LLM_DEFINE_TAG(GeometryCache);

void FGeometryCacheModule::StartupModule()
{
	LLM_SCOPE_BYTAG(GeometryCache);

#if WITH_EDITOR
	FGeometryCacheEdModule& Module = FModuleManager::LoadModuleChecked<FGeometryCacheEdModule>(TEXT("GeometryCacheEd"));
#endif

	IGeometryCacheStreamingManager::Register();

	FCodecV1Decoder::InitLUT();

	UNiagaraGeometryCacheRendererProperties::InitCDOPropertiesAfterModuleStartup();
}

void FGeometryCacheModule::ShutdownModule()
{
	IGeometryCacheStreamingManager::Unregister();
}
