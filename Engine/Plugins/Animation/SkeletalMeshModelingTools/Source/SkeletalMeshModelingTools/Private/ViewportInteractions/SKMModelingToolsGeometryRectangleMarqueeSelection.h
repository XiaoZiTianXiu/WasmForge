// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorDragTools/MarqueeSelectInteraction.h"
#include "SKMModelingToolsGeometryRectangleMarqueeSelection.generated.h"

class UGeometrySelectionManager;

UCLASS(MinimalAPI, Transient)
class USkeletalMeshModelingToolsGeometryRectangleMarqueeSelection : public UMarqueeSelectInteraction
{
	GENERATED_BODY()

public:
	USkeletalMeshModelingToolsGeometryRectangleMarqueeSelection();

	void BindSelectionManager(UGeometrySelectionManager* InSelectionManager);

	virtual FInputRayHit CanBeginClickDragSequence(const FInputDeviceRay& PressPos) override;
	virtual void OnDragStart(const FInputDeviceRay& InPressPos) override;
	virtual void OnDrag(const FDragArgs& InDrag) override;
	virtual void OnDragEnd(const FInputDeviceRay& InReleasePos) override;

protected:
	TWeakObjectPtr<UGeometrySelectionManager> SelectionManager;
};

