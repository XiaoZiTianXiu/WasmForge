// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API ENGINE_API

struct FMeshDescription;

struct FMeshDeformerGeometryReadbackVertexDataArrays
{
	int32 LODIndex = INDEX_NONE;
	TArray<FVector3f> Positions;
	TArray<FVector3f> Normals;
	TArray<FVector3f> Tangents;
	TArray<FVector4f> Colors;
};

struct FMeshDeformerGeometryReadbackRequest
{
	UE_API ~FMeshDeformerGeometryReadbackRequest();

	TFunction<void(const FMeshDescription&)> MeshDescriptionCallback_AnyThread;
	bool bMeshDescriptionHandled = false;
	
	TFunction<void(const FMeshDeformerGeometryReadbackVertexDataArrays&)> VertexDataArraysCallback_AnyThread;
	bool bVertexDataArraysHandled = false;
};

#undef UE_API
