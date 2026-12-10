// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BaseDaySequenceActor.h"

#include "SunMoonDaySequenceActor.generated.h"

#define UE_API DAYSEQUENCE_API

/**
 * A Day Sequence Actor that represents a physically accurate 24 hour day cycle.
 */
UCLASS(MinimalAPI, Blueprintable)
class ASunMoonDaySequenceActor
	: public ABaseDaySequenceActor
{
	GENERATED_BODY()

public:
	UE_API ASunMoonDaySequenceActor(const FObjectInitializer& Init);

protected:
	UPROPERTY(VisibleDefaultsOnly, BlueprintReadOnly, Category= "Day Sequence", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDirectionalLightComponent> MoonComponent;
};

#undef UE_API
