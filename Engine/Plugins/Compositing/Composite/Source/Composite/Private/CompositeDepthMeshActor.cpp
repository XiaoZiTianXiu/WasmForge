// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeDepthMeshActor.h"

#include "Components/CompositeDepthMeshComponent.h"

ACompositeDepthMeshActor::ACompositeDepthMeshActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	CompositeDepthMeshComponent = CreateDefaultSubobject<UCompositeDepthMeshComponent>(TEXT("DefaultCompositeMeshComponent"));
	SetRootComponent(CompositeDepthMeshComponent);
}

ACompositeDepthMeshActor::~ACompositeDepthMeshActor() = default;

