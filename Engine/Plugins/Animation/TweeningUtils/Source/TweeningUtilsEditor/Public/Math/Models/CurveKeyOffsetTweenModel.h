// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CurveEditorTypes.h"
#include "TweenModel.h"
#include "Containers/Map.h"
#include "Math/ContiguousKeyMapping.h"
#include "Misc/Attribute.h"
#include "Misc/FrameRate.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

#define UE_API TWEENINGUTILSEDITOR_API

class FCurveEditor;

namespace UE::TweeningUtilsEditor
{

/**
 * Shared base for "offset" tween tools that recompute each blended key's value as
 *     NewY = OldY + ScaledBlendValue * OffsetFunction(KeyFrameNumber)
 * where the offset depends only on the key's (display) frame number. Subclasses implement ComputeBlendedValue,
 * which typically forwards to one of the Blend_To* functions in KeyBlendingFunctions.h.
 *
 * The frame number is the key's input time (in seconds, as stored by the curve editor) converted to display frames
 * via the curve editor's input snap rate, which is captured once at StartBlendOperation.
 *
 * This mirrors the "complex blend" pattern of FCurveTimeOffsetTweenModel: these blends need per-drag / contextual
 * state (a random noise seed, the frame rate) that the generic TweenRange<EBlendFunction> template can't carry, so
 * they are driven by dedicated models instead of being registered as TweenRange-able functions.
 */
class FCurveKeyOffsetTweenModel : public FTweenModel, public FNoncopyable
{
public:

	UE_API explicit FCurveKeyOffsetTweenModel(TAttribute<TWeakPtr<FCurveEditor>> InWeakCurveEditor);

	//~ Begin FTweenModel Interface
	UE_API virtual void StartBlendOperation() override;
	UE_API virtual void StopBlendOperation() override;
	UE_API virtual void BlendValues(float InNormalizedValue) override;
	//~ End FTweenModel Interface

	/** @return Whether StartBlendOperation found keys to blend */
	UE_API bool HasBlendTarget() const;

protected:

	/**
	 * @param InCurveId The curve the current key belongs to. Lets subclasses vary the offset per curve (e.g. a per-curve noise seed).
	 * @param InScaledBlendValue The blend value already scaled by the model's scale mode (see FTweenModel::ScaleBlendValue).
	 * @param InCurrentKey The current key being blended (use its Y as the base value to offset from).
	 * @param InFrameNumber The current key's time expressed as a (display) frame number.
	 * @return The new Y value the current key should have.
	 */
	virtual double ComputeBlendedValue(const FCurveModelID& InCurveId, double InScaledBlendValue, const FVector2d& InCurrentKey, double InFrameNumber) const = 0;

	/** Optional hook called at the start of each blend (drag). Use to (re)initialize per-drag state, e.g. a random seed. */
	virtual void OnStartBlend() {}

	/** @return The key's input time (seconds) converted to a (display) frame number using the cached snap rate. */
	UE_API double TimeToFrame(double InTimeSeconds) const;

	/** The curve editor on which to tween the curves. */
	const TAttribute<TWeakPtr<FCurveEditor>> WeakCurveEditor;

	/** Created in StartBlendOperation and used for the entirety of the blend operation. */
	FContiguousKeyMapping ContiguousKeySelection;

	/** Display frame rate captured at StartBlendOperation; used to convert key times (seconds) to frame numbers. */
	FFrameRate DisplayRate = FFrameRate(30, 1);
};

/** Tween tool that offsets blended keys' values by Perlin noise, with a fresh random seed per curve each drag. */
class FCurveNoiseTweenModel : public FCurveKeyOffsetTweenModel
{
public:

	using FCurveKeyOffsetTweenModel::FCurveKeyOffsetTweenModel;

protected:

	//~ Begin FCurveKeyOffsetTweenModel Interface
	UE_API virtual void OnStartBlend() override;
	UE_API virtual double ComputeBlendedValue(const FCurveModelID& InCurveId, double InScaledBlendValue, const FVector2d& InCurrentKey, double InFrameNumber) const override;
	//~ End FCurveKeyOffsetTweenModel Interface

private:

	/**
	 * Random offset into the noise field per blended curve, re-rolled each drag so the pattern differs every time and
	 * each curve gets its own independent noise (so identical curves don't pick up the exact same jitter).
	 */
	TMap<FCurveModelID, double> SeedOffsetByCurve;
};

/** Tween tool that offsets blended keys' values along a sinusoid. Blends identically for every curve. */
class FCurveWaveTweenModel : public FCurveKeyOffsetTweenModel
{
public:

	using FCurveKeyOffsetTweenModel::FCurveKeyOffsetTweenModel;

protected:

	//~ Begin FCurveKeyOffsetTweenModel Interface
	UE_API virtual double ComputeBlendedValue(const FCurveModelID& InCurveId, double InScaledBlendValue, const FVector2d& InCurrentKey, double InFrameNumber) const override;
	//~ End FCurveKeyOffsetTweenModel Interface
};

} // namespace UE::TweeningUtilsEditor

#undef UE_API
