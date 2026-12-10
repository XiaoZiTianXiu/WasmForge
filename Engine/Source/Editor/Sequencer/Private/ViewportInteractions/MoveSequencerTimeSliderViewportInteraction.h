// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "ViewportInteractions/ViewportDragInteraction.h"
#include "MovieSceneFwd.h"
#include "MoveSequencerTimeSliderViewportInteraction.generated.h"

class FSequencerEdMode;
/**
 * 
 */
UCLASS()
class SEQUENCER_API UMoveSequencerTimeSliderViewportInteraction : public UViewportDragInteraction
{
	GENERATED_BODY()
	
public:
	UMoveSequencerTimeSliderViewportInteraction();
	
	virtual bool CanBeActivated() const override;
	virtual void OnDragStart(const FInputDeviceRay& InDragStartPos) override;
	virtual void OnDragDelta(float InMouseDeltaX, float InMouseDeltaY) override;
	virtual void OnDragEnd(const FInputDeviceRay& InDragEndPos) override;
	
	FSequencerEdMode* EdMode = nullptr;
	
private:
	float AccumulatedChange = 0.0f;
	FFrameTime StartingFrame;
	EMovieScenePlayerStatus::Type NextPlayerStatus = EMovieScenePlayerStatus::Stopped;
};
