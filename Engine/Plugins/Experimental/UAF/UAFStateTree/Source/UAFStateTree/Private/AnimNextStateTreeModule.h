// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAnimNextStateTreeModule.h"
#include "UObject/TopLevelAssetPath.h"

namespace UE::UAF::StateTree
{

class FAnimNextStateTreeModule : public IAnimNextStateTreeModule
{
public:
	virtual void ShutdownModule() override;
	virtual void StartupModule() override;
	
private:
	FTopLevelAssetPath UAFStateTreeClassPath;
};

}
