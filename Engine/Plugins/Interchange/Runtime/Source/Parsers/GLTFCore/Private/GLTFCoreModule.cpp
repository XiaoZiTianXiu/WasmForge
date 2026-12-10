// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GLTFCoreModule.h"


/**
 * glTF Core module implementation (private)
 */
class FGLTFCoreModule : public IGLTFCoreModule
{

public:
	virtual void StartupModule() override {}

	virtual void ShutdownModule() override {}
};

IMPLEMENT_MODULE(FGLTFCoreModule, GLTFCore);
