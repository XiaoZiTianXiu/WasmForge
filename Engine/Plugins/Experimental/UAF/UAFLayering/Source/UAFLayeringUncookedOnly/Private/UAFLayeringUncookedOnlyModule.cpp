// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFLayeringUncookedOnlyModule.h"

#define LOCTEXT_NAMESPACE "FUAFLayeringEditorModule"

namespace UE::UAF::Layering
{
void FUAFLayeringUncookedOnlyModule::StartupModule()
{
}

void FUAFLayeringUncookedOnlyModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FUAFLayeringUncookedOnlyModule, UAFLayeringUncookedOnly)
}

#undef LOCTEXT_NAMESPACE
	
