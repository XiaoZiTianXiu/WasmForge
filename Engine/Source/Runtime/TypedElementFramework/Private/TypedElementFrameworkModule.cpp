// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/Framework/TypedElementRegistry.h"
#include "Modules/ModuleManager.h"

class FTypedElementFrameworkModule : public FDefaultModuleImpl
{
public:
	virtual void StartupModule() override
	{
		UTypedElementRegistry::Private_InitializeInstance();
	}

	virtual void ShutdownModule() override
	{
		UTypedElementRegistry::Private_ShutdownInstance();
	}
};

IMPLEMENT_MODULE(FTypedElementFrameworkModule, TypedElementFramework)
