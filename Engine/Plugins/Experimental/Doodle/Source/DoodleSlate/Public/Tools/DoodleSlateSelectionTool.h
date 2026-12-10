// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Containers/Map.h"
#include "DoodleSceneFunctions.h"
#include "GenericPlatform/ICursor.h"
#include "HAL/Platform.h"
#include "Math/MathFwd.h"
#include "Math/Vector2D.h"
#include "Misc/Guid.h"

#define UE_API DOODLESLATE_API

namespace UE::Doodle
{

struct FDoodleScene;
struct FSlateToolContext;
struct FSlateToolPaintArgs;

/** Tool able to select primitives and move them around in the committed scene. */
struct FSlateSelectionTool
{
	UE_API void OnStart(const FSlateToolContext& InContext);
	UE_API void OnUpdate(const FSlateToolContext& InContext);
	UE_API void OnCommit(const FSlateToolContext& InContext);
	UE_API void OnEnd(const FSlateToolContext& InContext);
	UE_API int32 OnPaint(const FSlateToolPaintArgs& InArgs) const;
	UE_API EMouseCursor::Type OnCursorQuery() const;

private:
	/** How the primitives a hit test found change the current selection */
	enum class ESelectionBehavior : uint8
	{
		Set,
		Append,
		Remove,
	};

	enum class ESelectionHitTest : uint8
	{
		/**
		 * Overlap test will only get the first selection overlapping (highest draw order)
		 * instead of all the overlapping primitives. Only used for point selections.
		 */
		Single,
		Multi,
	};

	/**
	 * Returns the selection behavior to use for a given interaction.
	 * E.g. Holding CTRL returns Append, holding ALT returns Remove. Holding both just gets the first one handled (i.e. CTRL)
	 */
	static ESelectionBehavior GetSelectionBehavior(const FSlateToolContext& InContext);

	/** Modifies the canvas selection with the primitives that overlap the given canvas local space hit box */
	static void ModifySelection(const FSlateToolContext& InContext, const FBox2f& InHitBox, ESelectionBehavior InBehavior, ESelectionHitTest InHitTest);

	/** Box the marquee currently spans, or an invalid box when no marquee is being dragged */
	FBox2f MakeMarqueeBox() const;

	/** Called to begin moving/translating the selections. Only notifies the canvas the first time. */
	void BeginMoveSelection(const FSlateToolContext& InContext);

	/** Called when moving/translating the selections has ended. Does nothing if they were not being moved. */
	void EndMoveSelection(const FSlateToolContext& InContext);

	/** Offsets the selected primitives of the scene. Returns true if any primitive moved. */
	bool MoveScenePrimitives(FDoodleScene& InOutScene, const TSet<FGuid>& InSelectedIds, FVector2f InDelta);

	/** Indices of the selected primitives being moved, keyed by the geometry change id of the scene they were found in */
	TMap<FGuid, FScenePrimitiveIndices> MovedPrimitives;

	/** Selection change count of the canvas when MovedPrimitives was found */
	uint32 MovedSelectionChangeCount = 0;

	/** Local-space position where the current press started, used to detect a drag and to anchor the marquee */
	FVector2f StartPosition = FVector2f::ZeroVector;

	/** Local-space position the last handled interaction was at */
	FVector2f CurrentPosition = FVector2f::ZeroVector;

	/** Set while a marquee is being dragged, the marquee spanning StartPosition to CurrentPosition */
	bool bMarqueeActive = false;

	/** Set to true when the move selection should be done when mouse dragging */
	bool bPendingMoveSelection = false;

	/** Determines whether selections are currently being moved/translated */
	bool bMovingSelection = false;
};

} // UE::Doodle

#undef UE_API
