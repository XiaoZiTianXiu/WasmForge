// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/GameViewportClient.h"
#include "AuxiliaryGameViewportClient.generated.h"

#define UE_API MODULARVIEWPORTS_API

/**
 * Game viewport client used by FAuxiliaryGameInstance.
 *
 * Spawns player actor in response to viewport being attached.
 */
UCLASS(MinimalAPI)
class UAuxiliaryGameViewportClient : public UGameViewportClient
{
	GENERATED_BODY()

public:
	UE_API virtual void AddAssociation(FViewport& InViewport) override;
};

#undef UE_API
