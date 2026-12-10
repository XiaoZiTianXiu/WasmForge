// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "DisplayClusterStageActorTemplate.generated.h"

UCLASS(Abstract, BlueprintType, PerObjectConfig, config=EditorPerProjectUserSettings)
class DISPLAYCLUSTERLIGHTCARDEXTENDER_API UDisplayClusterStageActorTemplate : public UObject
{
	GENERATED_BODY()

public:
	virtual AActor* GetTemplateActor() const { return nullptr; }
	
public:
	/** If the user has marked this a favorite template. */
	UPROPERTY(Config)
	bool bIsFavorite;
};