// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Behaviors/ViewportClickBehavior.h"
#include "ViewportInteractions/ViewportClickInteraction.h"
#include "SKMModelingToolsGeometryDoubleClickSelection.generated.h"

class UGeometrySelectionManager;

UCLASS(MinimalAPI, Transient)
class USkeletalMeshModelingToolsGeometryDoubleClickBehavior : public UViewportClickBehavior
{
	GENERATED_BODY()

protected:
	virtual TOptional<FInputCapturePriority> GetCapturePriority(
		UE::Editor::ViewportInteractions::EInputStage Stage,
		const FInputDeviceState& InputState) const override;
};

UCLASS(MinimalAPI, Transient)
class USkeletalMeshModelingToolsGeometryDoubleClickSelection
	: public UViewportClickInteraction
{
	GENERATED_BODY()

public:
	USkeletalMeshModelingToolsGeometryDoubleClickSelection();
	virtual void BuildBehaviors() override;
	virtual void OnClickUp(const FInputDeviceRay& InClickPos) override;

	void BindSelectionManager(UGeometrySelectionManager* InSelectionManager);

	virtual TArray<FEditorModeID> GetUnsupportedModes() const override { return {}; }

protected:
	TWeakObjectPtr<UGeometrySelectionManager> SelectionManager;
};
