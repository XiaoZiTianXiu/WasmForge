// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Actor.h"
#include "AnimationEditorPreviewActor.generated.h"

#define UE_API PERSONA_API

UCLASS(MinimalAPI)
class AAnimationEditorPreviewActor : public AActor
{
	GENERATED_BODY()

public:
	/** AActor interface */
	UE_API virtual void K2_DestroyActor() override;
};

#undef UE_API
