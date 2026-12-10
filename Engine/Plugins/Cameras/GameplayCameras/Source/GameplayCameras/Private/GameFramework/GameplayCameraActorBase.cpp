// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameFramework/GameplayCameraActorBase.h"

#include "Core/CameraSystemEvaluator.h"
#include "GameFramework/GameplayCameraComponentBase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GameplayCameraActorBase)

#define LOCTEXT_NAMESPACE "GameplayCameraActorBase"

AGameplayCameraActorBase::AGameplayCameraActorBase(const FObjectInitializer& ObjectInit)
	: Super(ObjectInit)
{
}

void AGameplayCameraActorBase::CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult)
{
	Super::CalcCamera(DeltaTime, OutResult);
}

#undef LOCTEXT_NAMESPACE

