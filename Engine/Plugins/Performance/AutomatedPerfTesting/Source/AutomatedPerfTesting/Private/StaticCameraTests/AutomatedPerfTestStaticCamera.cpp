// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StaticCameraTests/AutomatedPerfTestStaticCamera.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AutomatedPerfTestStaticCamera)

AAutomatedPerfTestStaticCamera::AAutomatedPerfTestStaticCamera(const FObjectInitializer& ObjectInitializer)
: Super(ObjectInitializer)
{
	// disable tick on these actors, as it's not needed
	AActor::SetActorTickEnabled(false);
}
