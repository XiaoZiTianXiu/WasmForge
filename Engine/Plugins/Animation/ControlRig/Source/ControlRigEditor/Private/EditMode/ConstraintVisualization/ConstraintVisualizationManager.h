// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditMode/ConstraintVisualization/Models/AutoVisualizeConstraintsModel.h"
#include "EditMode/ConstraintVisualization/Models/ConstraintVisualizationModel.h"
#include "EditMode/ConstraintVisualization/Views/ConstraintVisualizationView.h"
#include "Templates/UnrealTemplate.h"

class FEditorViewportClient;
class FPrimitiveDrawInterface;
class FSceneView;
class FViewport;
class HHitProxy;
struct FViewportClick;

namespace UE::ControlRigEditor
{

/** Owns the constraint visualization feature and wires its parts together.*/
class FConstraintVisualizationManager : public FNoncopyable
{
public:

	FConstraintVisualizationManager();
	~FConstraintVisualizationManager();

	/** Called by the owning FControlRigEditModeToolkit. */
	void Render(const FSceneView* InView, FViewport* InViewport, FPrimitiveDrawInterface* InPDI) const;

	/** Forwarded from the owning FControlRigEditModeToolkit. @return Whether the click was handled. */
	bool HandleClick(FEditorViewportClient* InViewportClient, HHitProxy* HitProxy, const FViewportClick& Click);

	/** @return The model holding the set of constraints that are drawn. */
	FConstraintVisualizationModel& GetVisualizationModel() { return Model; }
	/** @return The model that decides which constraints are visualized. */
	FAutoVisualizeConstraintsModel& GetAutoVisualizeModel() { return AutoModel; }

private:

	/** Simple model that knows which constraints are supposed to be visualized. */
	FConstraintVisualizationModel Model;
	/** Automatically adds all constraints when the list of constraints changes. */
	FAutoVisualizeConstraintsModel AutoModel;

	/** Handles input on the visualization, such as clicking a drawn constraint. */
	FConstraintVisualizationView View;
};
}
