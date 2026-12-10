// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editor/UnrealEdTypes.h"
#include "DragToolInteraction.h"

#include "ViewportChangeInteraction.generated.h"

class FCanvas;
class FEditorViewportClient;
class FLevelEditorViewportClient;
class FSceneView;

UCLASS(MinimalAPI, Transient)
class UViewportChangeInteraction : public UDragToolInteraction
{
	GENERATED_BODY()

public:
	UViewportChangeInteraction();

	virtual void Draw(FCanvas* InCanvas, IToolsContextRenderAPI* InRenderAPI) override;

	//~ Begin IViewportClickDragBehaviorTarget
	virtual FInputRayHit CanBeginClickDragSequence(const FInputDeviceRay& InPressPos) override;
	virtual void OnBeginCapture(const FInputDeviceRay& InClickPressPos) override;
	virtual void OnDragStart(const FInputDeviceRay& InPressPos) override;
	virtual void OnDrag(const FDragArgs& InDrag) override;
	virtual void OnDragEnd(const FInputDeviceRay& InReleasePos) override;
	//~ End IViewportClickDragBehaviorTarget

private:
	ELevelViewportType GetDesiredViewportType() const;
	FText GetDesiredViewportTypeText() const;

	FVector2D ViewOptionOffset;
};
