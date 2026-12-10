// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryDataflowNodesPlugin.h"

#include "CoreMinimal.h"

#include "Dataflow/MeshBooleanNodes.h"

#define LOCTEXT_NAMESPACE "DataflowNodes"


void IGeometryDataflowNodesPlugin::StartupModule()
{
	UE::Dataflow::MeshBooleanNodes();
}

void IGeometryDataflowNodesPlugin::ShutdownModule()
{
}


IMPLEMENT_MODULE(IGeometryDataflowNodesPlugin, GeometryDataflowNodes)


#undef LOCTEXT_NAMESPACE
