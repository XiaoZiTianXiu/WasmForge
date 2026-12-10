// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimGenOfflineOverlayDrawing.h"
#include "Templates/SharedPointer.h"

#define UE_API ANIMGENOFFLINE_API

struct FDebugDrawer;
class ISequencer;
class UAnimGenOfflineGeneratorSection;
struct FAnimGenOfflineFootContactDebugData;

namespace UE::AnimGenOffline
{
	// Appearance of the foot contact markers drawn by DrawFootContactDebugData.
	struct FFootContactDrawParams
	{
		float CircleRadiusCm = 10.0f;

		// Height above the world ground plane the markers draw at, ignoring the joint's own height.
		float CircleLiftZCm = GroundOverlayLiftZCm;

		int32 NumCircleSegments = 20;

		// For paired feet (ball plus toe), true draws an oriented foot outline and false draws a circle
		// enclosing both joints. Unpaired points always draw a single circle.
		bool bDrawFootShape = true;

		// Consecutive planted frames form one footstep with a single marker until a joint moves farther than this on the ground
		// plane from the footstep's first frame. A sliding or turning foot then starts new footsteps, so the motion stays visible.
		float FootstepSplitDistanceCm = 2.0f;
	};

	// Reusable scratch buffer for DrawFootContactDebugData. Keep one of these on the persistent caller
	// and pass it in so the per frame draw reuses the allocation instead of reallocating every frame.
	struct FFootContactDrawScratch
	{
		// One flag per contact point, marking points a foot pair already drew.
		TArray<bool> PointDrawnByPair;
	};

	/**
	 * Maps the Sequencer playhead to a contact frame of the section and draws one marker per footstep, like the HighlightFrame overload.
	 * @param Drawer The debug drawer that receives the lines.
	 * @param FootContactData The foot contacts of the section's last generation.
	 * @param Section The section the contacts belong to, whose start maps the playhead to a contact frame.
	 * @param Sequencer The Sequencer whose playhead is highlighted, or null to highlight nothing.
	 * @param Scratch Buffers reused across calls so drawing does not allocate every frame.
	 * @param Params The marker appearance and the footstep split distance.
	 */
	UE_API void DrawFootContactDebugData(const FDebugDrawer& Drawer,
	                                     const FAnimGenOfflineFootContactDebugData& FootContactData,
	                                     const UAnimGenOfflineGeneratorSection& Section,
	                                     const TSharedPtr<ISequencer>& Sequencer,
	                                     FFootContactDrawScratch& Scratch,
	                                     const FFootContactDrawParams& Params = FFootContactDrawParams());

	/**
	 * Draws one marker per footstep of the planted foot contacts. A footstep is a run of consecutive planted frames in which the
	 * joint stays within Params.FootstepSplitDistanceCm of its first frame on the ground plane. For a paired foot both the rear and
	 * the front joint must be planted and stay within that distance.
	 * Paired rear and front points draw an oriented foot (or an enclosing circle), unpaired points a circle. Colors go by foot,
	 * left red and right green by convention.
	 * @param Drawer The debug drawer that receives the lines.
	 * @param FootContactData The foot contacts of a generation.
	 * @param HighlightFrame The contact frame of the playhead, or INDEX_NONE. A footstep containing it draws one bright marker at
	 *        that frame, every other footstep one dim marker at its middle frame.
	 * @param Scratch Buffers reused across calls so drawing does not allocate every frame.
	 * @param Params The marker appearance and the footstep split distance.
	 */
	UE_API void DrawFootContactDebugData(const FDebugDrawer& Drawer,
	                                     const FAnimGenOfflineFootContactDebugData& FootContactData,
	                                     int32 HighlightFrame,
	                                     FFootContactDrawScratch& Scratch,
	                                     const FFootContactDrawParams& Params = FFootContactDrawParams());
}

#undef UE_API
