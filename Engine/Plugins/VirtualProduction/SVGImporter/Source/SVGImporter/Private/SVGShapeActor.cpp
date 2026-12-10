// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SVGShapeActor.h"
#include "GameFramework/Actor.h"
#include "ProceduralMeshes/SVGDynamicMeshComponent.h"

ASVGShapeActor::ASVGShapeActor()
{
	SVGShape = CreateDefaultSubobject<USVGDynamicMeshComponent>(TEXT("SVGShapeComponent"));
	SetRootComponent(SVGShape);
}

void ASVGShapeActor::SetShape(const USVGDynamicMeshComponent* InShape)
{
	if (!SVGShape)
	{
		return;
	}

	SVGShape->InitializeFromSVGDynamicMesh(InShape);

#if WITH_EDITOR
	SetActorLabel(InShape->GetName());
#endif
}

TArray<UDynamicMeshComponent*> ASVGShapeActor::GetSVGDynamicMeshes()
{
	if (SVGShape)
	{
		return { GetShape() };
	}

	return {};
}
