// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Math/Color.h"
#include "TimePosing/TimePosingTypes.h"

#include "TimePosingSettings.generated.h"

/**
 * Per-project user settings for the Time Posing tool. Editable under
 * Editor Preferences > Plugins > Time Posing (or via the Settings menu).
 *
 * The widths control how the four anchors are seeded the first time Time Posing is
 * created for a Sequencer. Once seeded, the anchors persist and the user's manual
 * adjustments are preserved across toggles - the widths are not re-applied.
 *
 * LinkMode is consulted live every time the Sequencer's global time or range changes,
 * not just at seed time - switching it at runtime takes effect on the next change.
 */
UCLASS(config=EditorPerProjectUserSettings, MinimalAPI, meta=(DisplayName="Time Posing"))
class UTimePosingSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/**
	 * Seconds spanned by the central full-weight band - the distance from MiddleLeft to
	 * MiddleRight when the tool is first seeded. Only used on the first seed; user drags
	 * after that determine the live width.
	 *
	 * Zero is a valid value and is the default - it seeds MiddleLeft == MiddleRight so the
	 * full-weight band is a single frame at the playhead. Drag a middle anchor outward to
	 * widen the band.
	 */
	UPROPERTY(config, EditAnywhere, Category="Time Posing", meta=(ClampMin="0.0", UIMin="0.0"))
	double TimePoseCenterWidth = 0.0;

	/**
	 * Seconds spanned by each falloff band - the distance from FarLeft to MiddleLeft, and
	 * from MiddleRight to FarRight, when the tool is first seeded. Only used on the first
	 * seed.
	 */
	UPROPERTY(config, EditAnywhere, Category="Time Posing", meta=(ClampMin="0.01", UIMin="0.01"))
	double TimePoseFalloffWidth = 0.5;

	/**
	 * Falloff curve applied to both falloff bands. Consulted live every time a key's weight is
	 * computed, so changing it takes effect immediately on already-seeded ranges (it is not frozen
	 * at seed time).
	 */
	UPROPERTY(config, EditAnywhere, Category="Time Posing")
	ETimePosingFalloff Falloff = ETimePosingFalloff::EaseInEaseOut;

	/**
	 * How the anchors follow the Sequencer: slide with the current frame, sit on the selection
	 * (else playback) range with the middles around the current frame, or stay fixed.
	 */
	UPROPERTY(config, EditAnywhere, Category="Time Posing", meta=(DisplayName="Link Time Posing"))
	ETimePosingLinkMode LinkMode = ETimePosingLinkMode::CurrentFrame;

	/**
	 * When posing writes a delta, also drop a key at each of the four anchors (FarLeft, MiddleLeft,
	 * MiddleRight, FarRight) if the affected channel has none there yet. The far anchors are keyed at
	 * the current (unchanged) value so the pose is sealed inside the falloff range; the middles land
	 * on the fully-posed value. Existing keys at those frames keep their authored value.
	 */
	UPROPERTY(config, EditAnywhere, Category="Time Posing")
	bool bSetKeyOnBoundaries = false;

	/**
	 * Color of the solid full-weight band drawn between MiddleLeft and MiddleRight. Read on every
	 * paint, so edits show up on an already-seeded range without re-activating the tool.
	 *
	 * The alpha is ignored - the renderer applies its own band opacity.
	 */
	UPROPERTY(config, EditAnywhere, Category="Time Posing", meta=(HideAlphaChannel))
	FLinearColor CenterColor = UE::AIE::TimePosing::DefaultCenterColor;

	/**
	 * Color of the two falloff gradients (FarLeft to MiddleLeft, MiddleRight to FarRight) and of
	 * the four anchor bars. Read on every paint.
	 *
	 * The alpha is ignored - each gradient fades from fully transparent at its outer edge to the
	 * renderer's own opacity at the full-weight boundary.
	 */
	UPROPERTY(config, EditAnywhere, Category="Time Posing", meta=(HideAlphaChannel))
	FLinearColor FalloffColor = UE::AIE::TimePosing::DefaultFalloffColor;
};
