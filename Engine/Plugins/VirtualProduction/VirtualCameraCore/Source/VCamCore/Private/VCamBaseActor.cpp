// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VCamBaseActor.h"

#include "VCamComponent.h"

AVCamBaseActor::AVCamBaseActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	VCamComponent = ObjectInitializer.CreateDefaultSubobject<UVCamComponent>(this, TEXT("VCam"));
	VCamComponent->SetupAttachment(GetCameraComponent());
}