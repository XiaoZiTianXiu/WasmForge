// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Data/PCGStaticMeshResourceData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGStaticMeshResourceData)

PCG_DEFINE_TYPE_INFO(FPCGDataTypeInfoStaticMeshResource, UPCGStaticMeshResourceData)

void UPCGStaticMeshResourceData::Initialize(TSoftObjectPtr<UStaticMesh> InStaticMesh)
{
	StaticMesh = InStaticMesh;
}

FSoftObjectPath UPCGStaticMeshResourceData::GetResourcePath() const
{
	return StaticMesh.ToSoftObjectPath();
}
