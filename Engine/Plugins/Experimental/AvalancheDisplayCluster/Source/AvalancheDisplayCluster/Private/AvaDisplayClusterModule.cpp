// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaDisplayClusterModule.h"

#include "AvaDisplayClusterLog.h"
#include "Features/IModularFeatures.h"
#include "Modules/ModuleManager.h"
#include "SynchronizedEvents/AvaDisplayClusterSynchronizedEventsFeature.h"

DEFINE_LOG_CATEGORY(LogAvaDisplayCluster);

void FAvaDisplayClusterModule::StartupModule()
{
	SyncEventsFeature = MakeUnique<FAvaDisplayClusterSynchronizedEventsFeature>();
	IModularFeatures::Get().RegisterModularFeature(IAvaMediaSynchronizedEventsFeature::GetModularFeatureName(), SyncEventsFeature.Get());
}

void FAvaDisplayClusterModule::ShutdownModule()
{
	IModularFeatures::Get().UnregisterModularFeature(IAvaMediaSynchronizedEventsFeature::GetModularFeatureName(), SyncEventsFeature.Get());
	SyncEventsFeature.Reset();
}

IMPLEMENT_MODULE(FAvaDisplayClusterModule, AvalancheDisplayCluster)
