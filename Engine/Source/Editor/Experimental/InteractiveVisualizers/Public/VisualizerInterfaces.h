// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BoxTypes.h"
#include "CanvasTypes.h"
#include "Containers/Array.h"
#include "FrameTypes.h"
#include "InputState.h"
#include "Templates/SharedPointer.h"
#include "Templates/Function.h"
#include "UObject/NameTypes.h"
#include "Internationalization/Text.h"

class IToolsContextRenderAPI;
class IToolsContextQueriesAPI;
class IToolsContextTransactionsAPI;
class SWidget;

struct FInputDeviceRay;

namespace UE::InteractiveVisualizers
{

enum class EPivotOriginMode : uint8;
class FTransformTarget;
class ITransformer;
class ISelector;

/** Name used by the visualizer tool builder for registration with the tool manager. */
inline const FString VisualizerToolName = TEXT("VisualizerTool");

/**
 * IVisualizer is a generic interface for visualizing arbitrary kinds of objects and data.
 */
class IVisualizer
{
public:
	virtual ~IVisualizer() = default;

	virtual void Render(IToolsContextRenderAPI* RenderAPI) const = 0;
	virtual void DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* RenderAPI) const = 0;

	virtual FTransform GetTargetLocalToWorld() const = 0;									// local -> world
	virtual UE::Geometry::FAxisAlignedBox3d GetTargetBounds() const = 0;					// local space

	// Visualizers support handling of selection interactions by overriding this function.
	// The returned selector will be used to handle selection queries.
	virtual ISelector* GetSelector() { return nullptr; }
};

/**
 * ISelector is a generic interface to make a visualized object selectable.
 * Can provide a number of 'transform targets' in order to participate in interactive transforms.
 */
class ISelector
{
public:
	virtual ~ISelector() = default;

	/** Empties the current selection. */
	virtual void Clear() = 0;

	virtual bool HitTest(const FInputDeviceRay& ClickPos, const IToolsContextQueriesAPI* QueriesAPI) const = 0;
	virtual bool HandleClick(const FInputDeviceRay& ClickPos, const IToolsContextQueriesAPI* QueriesAPI) = 0;
	virtual bool HandleDelete() = 0;
	virtual bool HasSelection() const = 0;

	virtual UE::Geometry::FFrame3d GetSelectionFrame() const = 0;							// embedded in local space
	virtual UE::Geometry::FAxisAlignedBox3d GetSelectionBounds() const = 0;					// local space

	// Hover dispatch: UVisualizerTool calls these each frame while no other tool is active.
	// The tool's outer BeginHoverSequenceHitTest always returns a hit; individual selectors gate
	// via HoverHitTest so the tool can pick the best candidate without silencing the sequence.
	virtual FInputRayHit HoverHitTest(const FInputDeviceRay& Ray, const IToolsContextQueriesAPI* QueriesAPI) const { return FInputRayHit(); }
	virtual void OnHoverUpdate(const FInputDeviceRay& Ray, const IToolsContextQueriesAPI* QueriesAPI) {}
	virtual void OnHoverExit() {}

	// Selectors support interactive transforms by overriding this function.
	// The override may provide an arbitrary number of transform targets.
	virtual void EnumerateTransformTargets(TFunctionRef<void(const FTransformTarget&)>) const {}
};

/**
 * ITransformer is a generic interface to make a selection of a visualized object transformable.
 */
class ITransformer
{
public:
	virtual ~ITransformer() = default;

	struct FBeginParams
	{
		const UE::Geometry::FFrame3d Pivot;
		const bool bAltPressed;
	};

	virtual void Begin(const FBeginParams& InParams) = 0;
	virtual void ApplyTranslation(const FVector& InTranslation) = 0;
	virtual void ApplyRotation(const FQuat& InRotation) = 0;
	virtual void ApplyScale(const FVector& InScale) = 0;
	virtual void PostUpdate() {}
	virtual void End(IToolsContextTransactionsAPI* TransactionsAPI) = 0;
	virtual void Cancel() = 0;
};

/**
 * FTransformTarget represents a limited amount of information about a 'transform target'
 * Specifically, the frame of this target relative to the frame of the selection target,
 * the bounds of this target in the space of the selection target, and a factory which can be
 * invoked to created a transformer instance.
 */
class FTransformTarget
{
public:
	TUniqueFunction<TSharedPtr<ITransformer>()> MakeTransformer;
	UE::Geometry::FFrame3d TargetFrame;														// embedded in local space
	UE::Geometry::FAxisAlignedBox3d TargetBounds;											// local space
};

} // UE::InteractiveVisualizers
