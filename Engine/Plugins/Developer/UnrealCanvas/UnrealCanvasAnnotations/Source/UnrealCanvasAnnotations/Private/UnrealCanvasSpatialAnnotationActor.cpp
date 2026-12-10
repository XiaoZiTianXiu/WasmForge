// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationActor.h"
#include "UnrealCanvasSpatialAnnotationComponent.h"
#include "UnrealCanvasSpatialAnnotationMaterial.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	static const TCHAR* GCubeMeshPath = TEXT("/Engine/BasicShapes/Cube.Cube");
}

AUnrealCanvasSpatialAnnotationActor::AUnrealCanvasSpatialAnnotationActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bListedInSceneOutliner = false;

	ProxyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ProxyMesh"));
	RootComponent = ProxyMesh;
	ProxyMesh->SetMobility(EComponentMobility::Movable);
	ProxyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ProxyMesh->SetCastShadow(false);
	ProxyMesh->SetGenerateOverlapEvents(false);

	Annotation = CreateDefaultSubobject<UUnrealCanvasSpatialAnnotationComponent>(TEXT("Annotation"));
	Annotation->SetupAttachment(RootComponent);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(GCubeMeshPath);
	if (CubeFinder.Succeeded())
	{
		ProxyMesh->SetStaticMesh(CubeFinder.Object);
	}
}

void AUnrealCanvasSpatialAnnotationActor::SetShapeMesh(EUnrealCanvasAnnotationShape Shape)
{
	SetProxyMesh(LoadObject<UStaticMesh>(nullptr, UnrealCanvasAnnotationShapes::MeshPath(Shape)));
}

void AUnrealCanvasSpatialAnnotationActor::SetProxyMesh(UStaticMesh* Mesh)
{
	if (!ProxyMesh || !Mesh)
	{
		return;
	}
	ProxyMesh->SetStaticMesh(Mesh);
	RebuildMID();
}

void AUnrealCanvasSpatialAnnotationActor::EnsureMID()
{
	if (ProxyMID || !ProxyMesh)
	{
		return;
	}
	if (UMaterialInterface* BaseMaterial = UnrealCanvasSpatialAnnotation::GetProxyBaseMaterial())
	{
		ProxyMID = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		ProxyMesh->SetMaterial(0, ProxyMID);
	}
}

void AUnrealCanvasSpatialAnnotationActor::SetColor(FLinearColor InColor)
{
	if (Annotation)
	{
		Annotation->Color = InColor;
	}
	EnsureMID();
	if (ProxyMID)
	{
		ProxyMID->SetVectorParameterValue(TEXT("Color"), InColor);
	}
}

void AUnrealCanvasSpatialAnnotationActor::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITORONLY_DATA
	bListedInSceneOutliner = false;
#endif

	if (Annotation)
	{
		EnsureMID();
		if (ProxyMID)
		{
			ProxyMID->SetVectorParameterValue(TEXT("Color"), Annotation->Color);
		}
	}
}

void AUnrealCanvasSpatialAnnotationActor::RebuildMID()
{
	ProxyMID = nullptr;
	EnsureMID();
	if (ProxyMID && Annotation)
	{
		ProxyMID->SetVectorParameterValue(TEXT("Color"), Annotation->Color);
	}
}

void AUnrealCanvasSpatialAnnotationActor::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);
	RebuildMID();
}

#if WITH_EDITOR
void AUnrealCanvasSpatialAnnotationActor::PostEditImport()
{
	Super::PostEditImport();
	RebuildMID();
}

void AUnrealCanvasSpatialAnnotationActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	if (Annotation)
	{
		SetColor(Annotation->Color);
	}
}
#endif
