// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaShapePrimitiveFunctions.h"

#include "AvaShapeActor.h"
#include "DynamicMeshes/AvaShapeDynMeshBase.h"
#include "DynamicMeshes/AvaShapeRectangleDynMesh.h"

UAvaShapeRectangleDynamicMesh* UAvaShapeMeshFunctions::SetRectangle(
	AAvaShapeActor* ShapeActor
	, const FVector2D& Size
	, const FTransform& Transform)
{
	UAvaShapeRectangleDynamicMesh* Mesh = SetMesh<UAvaShapeRectangleDynamicMesh>(ShapeActor, Transform);

	if (!ensure(!Size.IsNearlyZero()))
	{
		return nullptr;
	}

	Mesh->SetSize2D(Size);

	return Mesh;
}

UAvaShapeDynamicMeshBase* UAvaShapeMeshFunctions::SetMesh(
	AAvaShapeActor* InShapeActor
	, const TSubclassOf<UAvaShapeDynamicMeshBase>& InMeshClass
	, const FTransform& InTransform)
{
	if (!ensure(InShapeActor))
	{
		return nullptr;
	}

	UAvaShapeDynamicMeshBase* Mesh = NewObject<UAvaShapeDynamicMeshBase>(InShapeActor, InMeshClass);
	if (!ensure(Mesh))
	{
		return nullptr;
	}

	InShapeActor->SetDynamicMesh(Mesh);

	return Mesh;
}
