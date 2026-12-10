// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/ContainersFwd.h"
#include "DoodleView.h"
#include "GenericPlatform/GenericApplication.h"
#include "Geometry/DoodleGeoOverlap.h"
#include "Internationalization/Text.h"
#include "Math/MathFwd.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"
#include "Primitives/DoodleBrushStyle.h"
#include "Primitives/DoodlePrimitive.h"
#include "Templates/FunctionFwd.h"

class FSlateWindowElementList;
struct FGeometry;
struct FGuid;

namespace UE::Doodle
{

struct FDoodleScene;
struct FEraserStyle;

/** Interface for the canvas hosting the tools. */
class ISlateToolContextCanvas
{
public:
	virtual ~ISlateToolContextCanvas() = default;

	/** The scene to draw new shapes to */
	virtual FDoodleScene& GetPreviewScene() = 0;

	/** Generates a primitive desc for a new primitive */
	virtual FPrimitiveDesc CreatePrimitiveDesc() = 0;

	/** Gets the brush style to use */
	virtual FBrushStyle GetBrushStyle() const = 0;

	/** Modifies the scene the canvas draws, describing the change so that it can be transacted */
	virtual void ModifyScenes(FText InDescription, TFunctionRef<bool(FDoodleScene&)> InFunc) = 0;

	/** Ids of the primitives the canvas currently has selected */
	virtual const TSet<FGuid>& GetSelectedPrimitives() const = 0;

	/** Replaces the primitives the canvas has selected */
	virtual void SetSelectedPrimitives(TSet<FGuid> InPrimitiveIds) = 0;

	/** Returns the number of times the selection was replaced */
	virtual uint32 GetSelectionChangeCount() const = 0;

	/** Gets the bounding box of the current selection in canvas local space, or an invalid box when nothing is selected */
	virtual FBox2f GetSelectionBox() const = 0;

	/**
	 * Invokes the given functor for the id of each primitive overlapping the given canvas local space box, in reverse draw order.
	 * The options pick which geometry counts. The operation is stopped if the functor returns false.
	 * Can be called from several threads at once while the canvas doesn't change.
	 */
	virtual void ForEachPrimitiveOverlapping(const FBox2f& InLocalBox, TFunctionRef<bool(const FGuid&)> InFunc, const FGeometryOverlapOptions& InOptions = FGeometryOverlapOptions()) const = 0;

	/** Gets the transform mapping the scene's view box space to the canvas' local space */
	virtual FViewTransform GetViewTransform() const = 0;

	/** Notifies that the selection started being moved, so that all of the movement can be transacted as one change */
	virtual void BeginMoveSelection() = 0;

	/** Notifies that the selection stopped being moved */
	virtual void EndMoveSelection() = 0;

	/**
	 * Replaces the points of the path the erase mask hides in the active scenes, starting from the given index. The mask hides one path until it is cleared.
	 * The points are in the scene's view box space, with one radius per point.
	 */
	virtual void UpdateEraseMaskPath(int32 InFirstChangedPoint, TConstArrayView<FVector2f> InPoints, TConstArrayView<float> InRadii, const FEraserStyle& InStyle) = 0;

	/** Shows again everything the erase mask hides */
	virtual void ClearEraseMask() = 0;
};

/** What a tool acts on for a single step of an interaction */
struct FSlateToolContext
{
	/** Canvas that owns the tool */
	ISlateToolContextCanvas& Canvas;

	/** If set, point that the tool should act on, in the scene's view box space */
	TOptional<FVector2f> Point;

	/** The value of 'Point' above in the canvas' local space */
	TOptional<FVector2f> CanvasPoint;

	/** Additional points prior before the point above, in the order they were captured, in the scene's view box space. */
	TArray<FVector2f> IntermediatePoints;

	/** Pressure (0 to 1) at the point above. Unset until the tablet reports pressure. */
	TOptional<float> Pressure;

	/** Pressures at the intermediate points above, one per point when pressure is reported */
	TArray<float> IntermediatePressures;

	/** How much the pointer moved since the previous step, in the scene's view box space */
	FVector2f Delta = FVector2f::ZeroVector;

	/** Modifier keys held for this step */
	FModifierKeysState ModifierKeys;
};

/** What a tool paints itself from */
struct FSlateToolPaintArgs
{
	/** Canvas that owns the tool */
	const ISlateToolContextCanvas& Canvas;

	/** Geometry allotted to the canvas */
	const FGeometry& AllottedGeometry;

	/** Element list the tool adds its draw elements to */
	FSlateWindowElementList& DrawElements;

	/** Maps the scene's view box space to the canvas' local space */
	FViewTransform ViewTransform;

	/** If set, position of the pointer in the canvas' local space. Unset while the pointer is away from the canvas or the engine is throttled. */
	TOptional<FVector2f> CursorPosition;

	/** First layer the tool may paint into. A tool needing more paints above it and returns the last layer it used. */
	int32 LayerId = 0;
};

} // UE::Doodle
