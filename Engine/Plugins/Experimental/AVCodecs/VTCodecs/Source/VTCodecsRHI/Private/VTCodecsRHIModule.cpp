// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "RHI.h"

#include "VT.h"
#include "AVUtility.h"


class FVTCodecRHI : public IModuleInterface
{
public:
    virtual void StartupModule() override
    {
        if (FApp::CanEverRender())
        {
            FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
                {
#if PLATFORM_IOS
					// On iOS, GRHIVendorId is not set so IsRHIDeviceApple returns false
					const_cast<FVT&>(FAPI::Get<FVT>()).bHasCompatibleGPU = true;
#else // PLATFORM_IOS
					const_cast<FVT&>(FAPI::Get<FVT>()).bHasCompatibleGPU = IsRHIDeviceApple();
#endif // PLATFORM_IOS
                });
        }
    }
};

IMPLEMENT_MODULE(FVTCodecRHI, VTCodecsRHI);
