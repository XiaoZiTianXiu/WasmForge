// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Math/MathFwd.h"

#include "InterchangeLODMeshData.generated.h"

/**
* This helper struct is placed here, so that we can implement support for it in AttributeStorage.h
*/
USTRUCT(BlueprintType)
struct FInterchangeLODMeshData
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interchange | LOD | MeshData")
	FString MeshUid;

	/*
	* Used for Rigid to RiggedMesh conversions to identify the bone targeting given Mesh.
	* Also used for Rigid mesh instanced in a Skeleton to identify the bone targeting the given Mesh.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interchange | LOD | MeshData")
	FString SceneNodeName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interchange | LOD | MeshData")
	FTransform Transform;

	/*
	* Specifically and only used for re-skinning meshes to T0.
	*/
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interchange | LOD | MeshData")
	FTransform GeometricTransform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interchange | LOD | MeshData")
	FTransform PivotTransform;

	FInterchangeLODMeshData()
	{
	}

	FInterchangeLODMeshData(
		const FString& InMeshUid)
		: MeshUid(InMeshUid)
	{
	}

	FInterchangeLODMeshData(
		const FString& InMeshUid,
		const FTransform& InTransform)
		: MeshUid(InMeshUid)
		, Transform(InTransform)
	{
	}

	FInterchangeLODMeshData(
		const FString& InMeshUid, const FString& InSceneNodeName,
		const FTransform& InTransform, const FTransform& InGeometricTransform,
		const FTransform& InPivotTransform = FTransform::Identity)
		: MeshUid(InMeshUid)
		, SceneNodeName(InSceneNodeName)
		, Transform(InTransform)
		, GeometricTransform(InGeometricTransform)
		, PivotTransform(InPivotTransform)
	{
	}

	FString ToString() const
	{
		return FString::Printf(TEXT("NodeUid=%s SceneNodeName=%s Transform=%s GeometricTransform=%s PivotTransform=%s"),
			*MeshUid, *SceneNodeName, *Transform.ToString(), *GeometricTransform.ToString(), *PivotTransform.ToString());
	}

	//2 FString, 3 FTransform
	static constexpr int32 NumberOfAttributes() { return 5; };
};