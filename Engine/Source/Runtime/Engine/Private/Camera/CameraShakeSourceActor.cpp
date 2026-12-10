// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Camera/CameraShakeSourceActor.h"
#include "Camera/CameraShakeSourceComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CameraShakeSourceActor)


ACameraShakeSourceActor::ACameraShakeSourceActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	CameraShakeSourceComponent = ObjectInitializer.CreateDefaultSubobject<UCameraShakeSourceComponent>(this, TEXT("CameraShakeSourceComponent"));
	RootComponent = CameraShakeSourceComponent;
}

