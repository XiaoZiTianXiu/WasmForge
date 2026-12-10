// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"
#include "InteractiveToolManager.h"
#include "Behaviors/ViewportClickBehavior.h"
#include "Behaviors/ViewportClickDragBehavior.h"
#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "BaseBehaviors/KeyAsModifierInputBehavior.h"
#include "DataStorage/Handles.h"
#include "FrameTypes.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "VisualizerInterfaces.h"
#include "VisualizerPivotModes.h"
#include "InteractiveToolQueryInterfaces.h"

#include "VisualizerTool.generated.h"

struct FConvexVolume;

class IAssetViewport;
class UCombinedTransformGizmo;
class UTransformProxy;
class SWidget;

/**
 * Single visualizer tool which handles presentation, selection, and simple transformation of visualized types.
 * The tool does not operate on a concrete target, instead it deals with a dynamic set of targets.
 * Targets are interacted with indirectly through interfaces registered by external systems.
 */
UCLASS(MinimalAPI)
class UVisualizerTool : public UInteractiveTool, public IViewportClickBehaviorTarget, public IViewportClickDragBehaviorTarget, public IInteractiveToolEditorGizmoAPI, public IModifierToggleBehaviorTarget
{
	GENERATED_BODY()

	using IVisualizer = UE::InteractiveVisualizers::IVisualizer;
	using ISelector =  UE::InteractiveVisualizers::ISelector;
	using ITransformer = UE::InteractiveVisualizers::ITransformer;
	using FTransformTarget = UE::InteractiveVisualizers::FTransformTarget;

	UE::InteractiveVisualizers::EPivotOrientationMode GetPivotOrientationMode() const;
	UE::InteractiveVisualizers::EPivotOriginMode GetPivotOriginMode() const;

private:

	/** UInteractiveTool Interface */
	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void Render(IToolsContextRenderAPI* RenderAPI) override;
	virtual void DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI) override;
	virtual void OnTick(float DeltaTime) override;

	/** IViewportClickBehaviorTarget Interface */
	virtual FInputRayHit IsHitByClick(const FInputDeviceRay& InClickPos) override;
	virtual void OnClickDown(const FInputDeviceRay& InClickPos) override;
	virtual void OnClickUp(const FInputDeviceRay& InClickPos) override;

	/** IViewportClickDragBehaviorTarget Interface */
	virtual FInputRayHit CanBeginClickDragSequence(const FInputDeviceRay& InClickPos) override;
	virtual void OnDragStart(const FInputDeviceRay& InDragStartPos) override;
	virtual void OnDrag(const FDragArgs& InDrag) override;
	virtual void OnDragEnd(const FInputDeviceRay& InDragEndPos) override;

	// Shared by IViewportClickBehaviorTarget & IViewportClickDragBehaviorTarget
	virtual void OnStateUpdated(const FInputDeviceState& InInputDeviceState) override;
	virtual void OnUpdateModifierState(int ModifierID, bool bIsOn) override;

	static constexpr int MoveModifierID = 1;
	static constexpr int CancelModifierID = 2;

	/** Updates the transform gizmo frame. If bSilent is true, the update is performed without invoking any callbacks. */
	void UpdateGizmo(bool bSilent = false);

	/** IInteractiveToolEditorGizmoAPI Interface */
	virtual bool GetAllowStandardEditorGizmos() override;

	/** Transform Handlers: */
	void BeginTransform(UTransformProxy* Proxy);
	void UpdateTransform(UTransformProxy* Proxy, FTransform Transform);
	void EndTransform(UTransformProxy* Proxy);

	/** Set in BeginTransform, updated each frame in UpdateTransform, reset in EndTransform. */
	TOptional<FTransform> LastProxyTransform;

	// The FFrame3d is the pivot of the transformer
	// we aren't actually using it here yet, we still pass to the transformer and let it cache
	// but we may decide to pre-transform deltas according to the pivot so that transformers don't have to repeat this logic
	TArray<TPair<TSharedPtr<ITransformer>, UE::Geometry::FFrame3d>> Transformers;

	// Used to trigger deferred gizmo updates when computing the gizmo position would be unsafe.
	// The primary use case is when a TEDS query callback needs to cause the gizmo position to update.
	bool bTransformGizmoDirty = false;

	/** State for screen-plane mouse transform mode. Presence means the mode is active. */
	struct FMouseTransformState
	{
		FTransform InitialTransform;		// proxy transform at activation, before UpdateTransform mutates LastProxyTransform
		TOptional<FVector> PlaneOrigin;		// first mouse intersection, defines the plane and zero-delta reference
	};
	TOptional<FMouseTransformState> MouseTransformState;

	/** Selector that currently owns hover (received OnHoverUpdate last frame). Null when idle. */
	ISelector* HoverOwner = nullptr;

	/** Tool State: */

	UPROPERTY()
	TObjectPtr<UViewportClickBehavior> ClickBehavior = nullptr;

	UPROPERTY()
    TObjectPtr<UTransformProxy> TransformProxy = nullptr;

    UPROPERTY()
	TObjectPtr<UCombinedTransformGizmo> TransformGizmo = nullptr;

	UPROPERTY(Transient, DuplicateTransient)
	TObjectPtr<UWorld> ToolWorld = nullptr;

	/** TEDS-related State: */

	FDelegateHandle OnEditorDataStorageFeaturesEnabledHandle;
	UE::Editor::DataStorage::QueryHandle ROVisualizerQuery = UE::Editor::DataStorage::InvalidQueryHandle;
	UE::Editor::DataStorage::QueryHandle RWVisualizerQuery = UE::Editor::DataStorage::InvalidQueryHandle;
	UE::Editor::DataStorage::QueryHandle CreateVisualizerObserverQuery = UE::Editor::DataStorage::InvalidQueryHandle;
	UE::Editor::DataStorage::QueryHandle DestroyVisualizerObserverQuery = UE::Editor::DataStorage::InvalidQueryHandle;

	/** TEDS Helpers: */

	// These execute a TEDS query and invoke the provided callback for all
	// Visualizers/Selectors/Transformers associated with the same UWorld as this tool.
	void ForEachVisualizer(TFunction<void(const IVisualizer* Visualizer)> Callback) const;
	void ForEachSelector(TFunction<void(ISelector* Selector)> Callback) const;
	void ForEachSelectorWithVisualizer(TFunction<void(ISelector* Selector, const IVisualizer* Visualizer)> Callback) const;
	void ForEachTransformer(TFunction<void(ITransformer* Transformer, const UE::Geometry::FFrame3d& Frame)> Callback) const;

public:

	void SetToolWorld(TObjectPtr<UWorld> InWorld)
	{
		ToolWorld = InWorld;
	}
};

UCLASS(MinimalAPI, Transient)
class UVisualizerToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()

public:

	inline static const FString ToolName = UE::InteractiveVisualizers::VisualizerToolName;

	virtual bool CanBuildTool(const FToolBuilderState& SceneState) const override { return true; }

	virtual UInteractiveTool* BuildTool(const FToolBuilderState& SceneState) const override;
};
