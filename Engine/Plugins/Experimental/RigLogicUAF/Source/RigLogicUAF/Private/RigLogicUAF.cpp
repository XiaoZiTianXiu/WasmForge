// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigLogicUAF.h"

DEFINE_LOG_CATEGORY(LogRigLogicUAF);

namespace UE::UAF
{
    void FRigLogicModule::StartupModule()
    {
        PostGarbageCollectHandle = FCoreUObjectDelegates::GetPostGarbageCollect().AddLambda([this]()
        {
            DataPoolDeprecated.GarbageCollect();
            DataPool.GarbageCollect();
        });
    }

    void FRigLogicModule::ShutdownModule()
    {
        FCoreUObjectDelegates::GetPostGarbageCollect().Remove(PostGarbageCollectHandle);
    }
} // namespace UE::UAF

IMPLEMENT_MODULE(UE::UAF::FRigLogicModule, RigLogicUAF)
