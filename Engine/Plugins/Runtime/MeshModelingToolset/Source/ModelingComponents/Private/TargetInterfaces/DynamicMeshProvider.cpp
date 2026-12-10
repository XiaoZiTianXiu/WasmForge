// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TargetInterfaces/DynamicMeshProvider.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "TargetInterfaces/MeshTargetInterfaceTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DynamicMeshProvider)

#define LOCTEXT_NAMESPACE "DynamicMeshProvider"

using namespace UE::Geometry;

FDynamicMesh3 IDynamicMeshProvider::GetDynamicMesh(bool bRequestTangents)
{
	FGetMeshParameters GetMeshParams;
	GetMeshParams.bWantMeshTangents = bRequestTangents;
	return GetDynamicMesh(GetMeshParams);
}

FDynamicMesh3 IDynamicMeshProvider::GetDynamicMesh(const FGetMeshParameters& InGetMeshParams)
{
	return GetDynamicMesh();
}

#undef LOCTEXT_NAMESPACE 
