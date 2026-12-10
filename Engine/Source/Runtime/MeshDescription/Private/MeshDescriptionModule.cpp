// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IMeshDescriptionModule.h"
#include "Modules/ModuleManager.h"

class FMeshDescriptionModule : public IMeshDescriptionModule
{
public:

	FMeshDescriptionModule()
	{
	}

	virtual void StartupModule() override
	{
		// Register any modular features here
	}

	virtual void ShutdownModule() override
	{
		// Unregister any modular features here
	}

private:

};

IMPLEMENT_MODULE( FMeshDescriptionModule, MeshDescription );
