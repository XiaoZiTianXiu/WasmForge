// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PropertyBindingUtilsModule.h"

#define LOCTEXT_NAMESPACE "PropertyBindingUtils"

class FPropertyBindingUtilsModule : public IPropertyBindingUtilsModule
{
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

IMPLEMENT_MODULE(FPropertyBindingUtilsModule, PropertyBindingUtils)

void FPropertyBindingUtilsModule::StartupModule()
{
}

void FPropertyBindingUtilsModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
