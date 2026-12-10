// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeMeshActor.h"

#include "Components/CompositeMeshComponent.h"

ACompositeMeshActor::ACompositeMeshActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	CompositeMeshComponent = CreateDefaultSubobject<UCompositeMeshComponent>(TEXT("DefaultCompositeMeshComponent"));
	SetRootComponent(CompositeMeshComponent);
}

ACompositeMeshActor::~ACompositeMeshActor() = default;

