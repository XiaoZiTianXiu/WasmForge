// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

namespace UE::UAF::Tests
{

class FModule : public IModuleInterface
{
public:
};

}

IMPLEMENT_MODULE(UE::UAF::Tests::FModule, UAFTestSuite)
