// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChooserModule.h"
#include "Modules/ModuleManager.h"
#include "ObjectTrace.h"
#include "Features/IModularFeatures.h"

void FChooserModule::StartupModule()
{
	IModularFeatures::Get().RegisterModularFeature(IRewindDebuggerRuntimeExtension::ModularFeatureName, &ChooserExtension);
}

void FChooserModule::ShutdownModule()
{
	IModularFeatures::Get().UnregisterModularFeature(IRewindDebuggerRuntimeExtension::ModularFeatureName, &ChooserExtension);
}

IMPLEMENT_MODULE(FChooserModule, Chooser);
