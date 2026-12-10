// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "StrategyTouchControls.generated.h"

class AStrategyPlayerController;

/**
 *  Base class for additional touchscreen controls for a strategy game.
 *  Exposes some game commands to UI
 */
UCLASS(abstract)
class TP_TOPDOWN_API UStrategyTouchControls : public UUserWidget
{
	GENERATED_BODY()
	
protected:

	/** Pointer to the owning Strategy PC */
	TObjectPtr<AStrategyPlayerController> PlayerController;

public:

	/** Sets the owning Strategy PC pointer */
	void SetPlayerController(AStrategyPlayerController* PC);

	/** Syncs the camera zoom percentage with the UI. Called by the owning PC */
	UFUNCTION(BlueprintImplementableEvent, Category="UI", meta=(DisplayName="Set Zoom Percentage"))
	void BP_SetZoomPercentage(float Percentage);

protected:

	/** Resets the camera zoom level */
	UFUNCTION(BlueprintCallable, Category="UI")
	void ResetZoom();

	/** Toggles between select all units and deselect all units. */
	UFUNCTION(BlueprintCallable, Category="UI")
	void ToggleSelectAllUnits();

	/** Sets the camera zoom percentage level */
	UFUNCTION(BlueprintCallable, Category="UI")
	void SetZoomPercentage(float Percentage);
};
