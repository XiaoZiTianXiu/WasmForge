// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ViewportInteractions/ViewportDragInteraction.h"

#include "ViewportSkyRotationInteraction.generated.h"

class FAdvancedPreviewScene;

/**
 * Viewport interaction that rotates the sky environment.
 * Used in editors with an FAdvancedPreviewScene (e.g., Static Mesh Editor, Persona).
 */
UCLASS(MinimalAPI, Transient)
class UViewportSkyRotationInteraction : public UViewportDragInteraction
{
	GENERATED_BODY()

public:
	ADVANCEDPREVIEWSCENE_API UViewportSkyRotationInteraction();

	virtual bool CanBeActivated() const override;
	virtual void OnDragDelta(float InMouseDeltaX, float InMouseDeltaY) override;

private:
	FAdvancedPreviewScene* GetAdvancedPreviewScene() const;
};
