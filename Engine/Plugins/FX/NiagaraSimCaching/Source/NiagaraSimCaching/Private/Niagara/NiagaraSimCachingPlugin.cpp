// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Niagara/NiagaraSimCachingPlugin.h"
#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(INiagaraSimCachingPlugin, NiagaraSimCaching)

DEFINE_LOG_CATEGORY(LogNiagaraSimCaching)

void INiagaraSimCachingPlugin::StartupModule()
{
}

void INiagaraSimCachingPlugin::ShutdownModule() 
{
}
