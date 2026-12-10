// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FoliageModule.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE( IFoliageModule, Foliage );

#if WITH_EDITOR
IFoliageEditModuleBase* IFoliageEditModuleBase::FoliageEditModulePtr = nullptr;

IFoliageEditModuleBase* IFoliageEditModuleBase::Get()
{
	return FoliageEditModulePtr;
}

void IFoliageEditModuleBase::SetFoliageEditModulePtr(IFoliageEditModuleBase* InFoliageEditModulePtr)
{
	FoliageEditModulePtr = InFoliageEditModulePtr;
}
#endif // WITH_EDITOR