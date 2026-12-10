// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DisplayClusterLightCardActor.h"
#include "StageActor/DisplayClusterStageActorTemplate.h"

#include "DisplayClusterLightCardTemplate.generated.h"

/**
 * A template asset to store appearance settings from Light Card actors.
 */
UCLASS(BlueprintType, NotBlueprintable, NotPlaceable)
class DISPLAYCLUSTERLIGHTCARDEDITOR_API UDisplayClusterLightCardTemplate : public UDisplayClusterStageActorTemplate
{
	GENERATED_BODY()

public:
	// UDisplayClusterStageActorTemplate
	virtual AActor* GetTemplateActor() const override { return LightCardActor; }
	// ~UDisplayClusterStageActorTemplate
	
public:
	/** The instanced template object containing user settings for the light card. */
	UPROPERTY(VisibleAnywhere, Instanced, Category = Template, NoClear, meta = (ShowOnlyInnerProperties))
	TObjectPtr<ADisplayClusterLightCardActor> LightCardActor;
};
