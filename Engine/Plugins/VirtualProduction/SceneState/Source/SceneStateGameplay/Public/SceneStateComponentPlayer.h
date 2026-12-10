// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SceneStatePlayer.h"
#include "SceneStateComponentPlayer.generated.h"

#define UE_API SCENESTATEGAMEPLAY_API

class AActor;
class USceneStateComponent;

/** Scene State Player for Scene State Components */
UCLASS(MinimalAPI)
class USceneStateComponentPlayer : public USceneStatePlayer
{
	GENERATED_BODY()

protected:
	UE_API AActor* GetActor() const;

	//~ Begin USceneStatePlayer
	UE_API virtual bool OnGetContextName(FString& OutContextName) const override;
	UE_API virtual bool OnGetContextObject(UObject*& OutContextObject) const override;
	//~ End USceneStatePlayer
};

#undef UE_API
