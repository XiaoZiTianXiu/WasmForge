// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SpatializationModule.h"
#include "Features/IModularFeatures.h"
#include "Modules/ModuleManager.h"


void FSpatializationModule::StartupModule()
{
	IModularFeatures::Get().RegisterModularFeature(FITDSpatializationPluginFactory::GetModularFeatureName(), &PluginFactory);
}

void FSpatializationModule::ShutdownModule()
{
	// Nothing done here for now.
}

IMPLEMENT_MODULE(FSpatializationModule, Spatialization)
