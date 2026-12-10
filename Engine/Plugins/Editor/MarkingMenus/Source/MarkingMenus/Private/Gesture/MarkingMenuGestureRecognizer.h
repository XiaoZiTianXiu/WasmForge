// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "MarkingMenuTypes.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"

/** Tuning values for the gesture recognizer. Distances are in Slate units, already DPI-scaled by the caller. */
struct FMarkingMenuGestureSettings
{
	/** Time after the trigger press before the menu is drawn, and the pause time that promotes a flick to visual mode. */
	double PopupDelaySeconds = 0.2;

	/** Movement below this distance is jitter and never counts as a gesture. */
	float DeadZone = 8.0f;

	/** Distance from the origin at which a slot becomes highlighted. */
	float SelectionRadius = 24.0f;
};

enum class EMarkingMenuGestureMode : uint8
{
	/** Waiting to learn whether this is a quick flick or a hold. */
	Pending,

	/** Quick flick: the menu is not drawn. */
	Marking,

	/** Hold or pause: the menu is drawn. */
	Visual,
};

/**
 * Decides between marking mode and visual mode for a trigger gesture. Pure logic with no
 * dependency on Slate or wall-clock time, so callers feed it positions and timestamps.
 */
class FMarkingMenuGestureRecognizer
{
public:
	/** Starts a gesture at InOrigin. Resets all state. bInStartVisual skips the hold delay, for a menu that replaces one already drawn. */
	void Begin(const FVector2f& InOrigin, double InTime, const FMarkingMenuGestureSettings& InSettings, bool bInStartVisual = false);

	/** Feeds an absolute cursor position. */
	void Update(const FVector2f& InPosition, double InTime);

	/** Advances time-based transitions without a cursor move. */
	void Tick(double InTime);

	EMarkingMenuGestureMode GetMode() const;

	/** True once the cursor has moved past the dead zone; stays true for the rest of the gesture. */
	bool HasLeftDeadZone() const;

	/** Slot under the current offset, or unset inside the selection radius. Valid in every mode. */
	TOptional<EMarkingMenuSlot> GetHighlightedSlot() const;

	/** Current cursor position minus the origin. */
	FVector2f GetOffset() const;

	/** The time the cursor last moved past the dead zone, or the gesture's start; a pause is measured from it. */
	double GetPauseStartTime() const;

private:
	FMarkingMenuGestureSettings Settings;
	EMarkingMenuGestureMode Mode = EMarkingMenuGestureMode::Pending;
	double StartTime = 0.0;

	/** Last position the cursor was known to have moved from; a pause is measured since AnchorTime. */
	FVector2f Anchor = FVector2f::ZeroVector;
	double AnchorTime = 0.0;

	FVector2f Offset = FVector2f::ZeroVector;
	FVector2f Origin = FVector2f::ZeroVector;
	bool bHasLeftDeadZone = false;
};

