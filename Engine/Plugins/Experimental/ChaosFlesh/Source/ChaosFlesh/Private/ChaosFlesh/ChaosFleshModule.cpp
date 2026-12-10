// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosFlesh/ChaosFleshModule.h"
#include "Modules/ModuleManager.h"

//////////////////////////////////////////////////////////////////////////
// FChaosFleshModule

class FChaosFleshModule : public IChaosFleshModuleInterface
{
  public:
    virtual void StartupModule() override
    {
        check(GConfig);
    }

    virtual void ShutdownModule() override
    {
    }

};

//////////////////////////////////////////////////////////////////////////

IMPLEMENT_MODULE(FChaosFleshModule, ChaosFlesh);
