// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataflowMedialSkeletonModule.h"

#include "CoreMinimal.h"

#define LOCTEXT_NAMESPACE "DataflowMedialSkeleton"


void IGeometryDataflowMedialSkeletonPlugin::StartupModule()
{
}

void IGeometryDataflowMedialSkeletonPlugin::ShutdownModule()
{
}


IMPLEMENT_MODULE(IGeometryDataflowMedialSkeletonPlugin, DataflowMedialSkeleton)


#undef LOCTEXT_NAMESPACE
