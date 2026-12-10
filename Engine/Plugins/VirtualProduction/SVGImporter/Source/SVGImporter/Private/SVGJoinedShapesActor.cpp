// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SVGJoinedShapesActor.h"
#include "ProceduralMeshes/JoinedSVGDynamicMeshComponent.h"

ASVGJoinedShapesActor::ASVGJoinedShapesActor()
{
	JointDynamicMeshComponent = CreateDefaultSubobject<UJoinedSVGDynamicMeshComponent>("JointDynamicMeshComponent");
	SetRootComponent(JointDynamicMeshComponent);
}

TArray<UDynamicMeshComponent*> ASVGJoinedShapesActor::GetSVGDynamicMeshes()
{
	return { GetDynamicMeshComponent() };
}

