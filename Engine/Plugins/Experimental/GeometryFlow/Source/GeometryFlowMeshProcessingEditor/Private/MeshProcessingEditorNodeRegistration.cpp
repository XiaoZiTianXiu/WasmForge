// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshProcessingEditorNodeRegistration.h"
#include "GeometryFlowNodeFactory.h"

#include "MeshProcessingNodes/MeshProcessingDataTypesEditor.h"
#include "MeshProcessingNodes/MeshAutoGenerateUVsNode.h"

void UE::GeometryFlow::FMeshProcessingEditorNodeRegistration::RegisterNodes()
{
	FString CategoryName("UVs");
	GEOMETRYFLOW_REGISTER_NODE_AND_SETTINGS_NODE(MeshAutoGenerateUVs)
}
