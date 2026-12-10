// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataSourceFiltering.h"
#include "Modules/ModuleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DataSourceFiltering)

IMPLEMENT_MODULE(FDefaultModuleImpl, SourceFilteringCore);


bool operator== (const FActorClassFilter& LHS, const FActorClassFilter& RHS)
{
	return LHS.ActorClass == RHS.ActorClass;
}
