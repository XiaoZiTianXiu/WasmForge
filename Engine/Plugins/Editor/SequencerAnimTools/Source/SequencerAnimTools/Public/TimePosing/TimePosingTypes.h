// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Layout/Geometry.h"
#include "Rendering/DrawElements.h"
#include "Misc/FrameNumber.h"

#include "TimePosingTypes.generated.h"

/** Falloff curve used on each side of the central full-weight range. */
UENUM(BlueprintType)
enum class ETimePosingFalloff : uint8
{
	Linear         UMETA(DisplayName = "Linear"),
	EaseIn         UMETA(DisplayName = "Ease In"),
	EaseOut        UMETA(DisplayName = "Ease Out"),
	EaseInEaseOut  UMETA(DisplayName = "Ease In / Ease Out"),
};

/** How the four anchors follow the Sequencer as the current time and ranges change. */
UENUM(BlueprintType)
enum class ETimePosingLinkMode : uint8
{
	/** All four anchors slide with the current time, keeping their offsets. */
	CurrentFrame   UMETA(DisplayName = "Link to Current Frame"),

	/** Far anchors sit on the selection range (else playback range); middles keep their half-widths around the current time. */
	AroundRange    UMETA(DisplayName = "Link Around Range"),

	/** Anchors stay where the user placed them. */
	Fixed          UMETA(DisplayName = "Keep Range Fixed"),
};

namespace UE::AIE::TimePosing
{
	/** Default falloff-band and anchor-bar color. Shared with UTimePosingSettings::FalloffColor. */
	inline constexpr FLinearColor DefaultFalloffColor = FLinearColor(1.00f, 0.091f, 0.00f, 1.0f);

	/** Default central full-weight band color. Shared with UTimePosingSettings::CenterColor. */
	inline constexpr FLinearColor DefaultCenterColor = FLinearColor(1.00f, 0.85f, 0.00f, 1.0f);

	/** Identifies one of the four anchors. Order is left-to-right along the timeline. */
	enum class EAnchor : uint8
	{
		FarLeft     = 0,
		MiddleLeft  = 1,
		MiddleRight = 2,
		FarRight    = 3,
	};

	/**
	 * View-agnostic paint context. Each host view (Curve Editor, SimpleView, SSequencer)
	 * fills this and hands it to TimePosingRendering. FrameToLocalPixelX is what makes
	 * the rendering portable: the host view encapsulates its own pixel/time mapping.
	 */
	struct FTimePosingPaintContext
	{
		/** The widget area we are painting into. */
		FGeometry Geometry;

		/** Element list to push draw commands onto. Owned by the caller. */
		FSlateWindowElementList* DrawElements = nullptr;

		/** Base draw layer; rendering may use this and a few above. */
		int32 LayerId = 0;

		ESlateDrawEffect DrawEffects = ESlateDrawEffect::None;

		/** Converts a sequence frame to a local pixel X within Geometry. */
		TFunction<double(FFrameNumber)> FrameToLocalPixelX;

		/** Falloff color - applied to the two outer gradient bands and the anchor bars. Orange by default. */
		FLinearColor FalloffColor = DefaultFalloffColor;

		/** Middle full-weight band color - applied to the solid fill between MiddleLeft and MiddleRight. Yellow by default. */
		FLinearColor CenterColor = DefaultCenterColor;
	};
}
