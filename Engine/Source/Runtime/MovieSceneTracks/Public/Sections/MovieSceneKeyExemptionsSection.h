// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Interface.h"
#include "Misc/FrameNumber.h"
#include "MovieSceneKeyExemptionsSection.generated.h"

struct FMovieSceneChannel;

/**
 * Editor operations a section may exempt individual keys from. Naming the operation lets a section exempt keys
 * per operation (the motivating case: the sub-frame companions of a space/constraint switch boundary).
 */
enum class EMovieSceneKeyExemptionOperation : uint8
{
	/** Curve-editor time-snap during a drag - snapping a companion would collapse it onto its on-frame partner. */
	KeySnap,
	/** FSequencer::JumpToNextKey playhead navigation. */
	JumpToNext,
	/** FSequencer::JumpToPreviousKey playhead navigation. */
	JumpToPrevious,
};

UINTERFACE(MinimalAPI)
class UMovieSceneKeyExemptionsSection : public UInterface
{
public:
	GENERATED_BODY()
};

/**
 * Optional trait for sections that own keys which must be excluded from specific editor operations - the
 * motivating case being the sub-frame companion of a space/constraint switch boundary. Only such sections implement it.
 */
class IMovieSceneKeyExemptionsSection
{
public:

	GENERATED_BODY()

	/**
	 * Whether the key on InChannel at InTime must be excluded from InOperation.
	 *
	 * @param InOperation The operation asking (snap, jump-to-next/previous, ...).
	 * @param InChannel   The channel the key belongs to.
	 * @param InTime      The key's time, in this section's tick resolution.
	 * @return true to exclude the key from the operation; false to treat it normally.
	 */
	virtual bool ShouldPrevent(EMovieSceneKeyExemptionOperation InOperation, const FMovieSceneChannel* InChannel, FFrameNumber InTime) const = 0;

	/**
	 * Whether InChannel is a space/constraint switch channel - the curve whose keys select which parent space (or
	 * active constraint) is in effect. A whole-channel property, not per-key; companion transform channels return false.
	 *
	 * @param InChannel The channel to classify.
	 * @return true if InChannel is a switch channel; false otherwise.
	 */
	virtual bool IsSwitchChannel(const FMovieSceneChannel* InChannel) const { return false; }
};
