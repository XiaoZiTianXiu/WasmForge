// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// FVector2D below. Unity builds get it from a blob neighbour; the farm's non-unity build does not.
#include "CoreMinimal.h"

class FRenderTarget;
class UUnrealCanvasSpatialAnnotationComponent;
struct FSlateFontInfo;

namespace UnrealCanvasSpatialAnnotation
{
	/** Returns the width a prompt line wraps at, in Slate units, in the prompt box and in the viewport labels. */
	float GetPromptWrapWidth();

	/** Sets the prompt wrap width. The prompt box sets it from its own width. */
	void SetPromptWrapWidth(float InWidth);

	/** Returns the font of a prompt, in the prompt box and in the viewport labels. */
	FSlateFontInfo GetPromptFont();

	void RegisterLabelDrawing();

	/** Also removes the click handler below. */
	void UnregisterLabelDrawing();

	/** Installs the label-click handler. Needs Slate, so call it once the engine loop is up. */
	void RegisterLabelClickHandling();

	void SetLabelsVisible(bool bVisible);
	bool AreLabelsVisible();

	/** Annotation whose label covers PixelPos in RenderTarget's viewport, topmost first. Game thread. */
	UUnrealCanvasSpatialAnnotationComponent* HitTestLabelAt(const FRenderTarget* RenderTarget, FVector2D PixelPos);
}
