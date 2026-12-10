// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CineCameraRigRail.h"
#include "AnimGenOfflineSplineActor.generated.h"

#define UE_API ANIMGENOFFLINE_API

class UCineSplineComponent;

UCLASS(MinimalAPI)
class AAnimGenOfflineSplineActor final : public ACineCameraRigRail
{
	GENERATED_BODY()

public:
	UE_API AAnimGenOfflineSplineActor(const FObjectInitializer& ObjectInitializer);

	UE_API UCineSplineComponent* GetSplineComponent() const;

	// Degrees added to the yaw the rail gives its mount, clockwise seen from above. Keyed over time it turns a character
	// that stands, which the place on the rail alone cannot do.
	UPROPERTY(Interp, EditAnywhere, BlueprintReadWrite, Category = "Rail Controls", meta = (Units = "degrees"))
	float FacingYawOffset = 0.0f;

	/**
	 * Places the mount, and with it the attached character, at the current rail position and facing offset.
	 * The rail does this by itself when it ticks. Call it when the rail properties change without a tick, such as during a Sequencer bake.
	 */
	UE_API void ApplyRailPosition();

protected:
	//~ Begin ACameraRig_Rail overrides.
	UE_API virtual void UpdateRailComponents() override;
	//~ End ACameraRig_Rail overrides.
};

#undef UE_API
