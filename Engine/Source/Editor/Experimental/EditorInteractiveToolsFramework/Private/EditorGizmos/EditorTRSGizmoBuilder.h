// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "EditorInteractiveGizmoSelectionBuilder.h"
#include "InteractiveGizmoBuilder.h"
#include "EditorGizmos/EditorTransformGizmoBuilder.h"

#include "EditorTRSGizmoBuilder.generated.h"

class UEditorTRSGizmo;
class UEditorTransformGizmoContextObject;
struct FGizmoCustomization;

/**
 * Gizmo builder for the TRS (Translate/Rotate/Scale) transform gizmo.
 * Creates and configures UEditorTRSGizmo instances based on the current scene selection.
 */
UCLASS(MinimalAPI)
class UEditorTRSGizmoBuilder : public UEditorTransformGizmoBuilder
{
	GENERATED_BODY()

public:
	//~ Begin UEditorInteractiveGizmoSelectionBuilder Interface

	/** Creates a new TRS gizmo instance configured for the current scene state. */
	virtual UInteractiveGizmo* BuildGizmo(const FToolBuilderState& SceneState) const override;

	/** Updates the given TRS gizmo to reflect changes in the current scene selection. */
	virtual void UpdateGizmoForSelection(UInteractiveGizmo* Gizmo, const FToolBuilderState& SceneState) override;

	//~ End UEditorInteractiveGizmoSelectionBuilder Interface
};
