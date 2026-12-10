// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/MathFwd.h"
#include "Misc/Optional.h"
#include "Templates/FunctionFwd.h"

/**
 * The blending functions are generally used to iterate through a contiguous set of keys.
 * 
 * Visualized it looks like .xxxxxx., where '.'are keys that are not blended and 'x' keys that are blended.
 * There can be no gap between the keys, so '.xx.xxx.' is not a blendable range: it would need to be split up into two ranges: '.xx.' and '.xxx.'.
 * @see ContiguousKeyMapping.h
 * 
 * Generally the blending functions share the following arguments:
 *	- BlendValue		- The user specified value based on which to blend. Range is in [-1.0, 1.0]. 
 *	- BeforeBlendRange	- The key right before the range of blended keys. Same as FirstBlended if there is no such key.
 *	- FirstBlended		- The first key in the range of blended keys.
 *	- BeforeCurrent		- The key before the currently blended one. If Current is the first key, this is BeforeBlendRange.
 *	- Current			- The key currently being blended.
 *	- AfterCurrent		- The key after the current blended one. 
 *	- LastBlended		- The last key in the range of blended keys. If current is the last key, this is AfterBlendRange.
 *	- AfterBlendRange	- The key right after the range of blended keys. Same as LastBlended if there is no such key.
 * The blend functions return the new Y value that the current key should have.
 */
namespace UE::TweeningUtils
{
/**
 * Blend values of -1 or 1 move all keys to be linearly interpolated between the heights of BeforeBlendRange or AfterBlendRange, respectively.
 * @return The new Y value that the current key should have.
 */
TWEENINGUTILS_API double Blend_ControlsToTween(double InBlendValue, const FVector2d& InBeforeBlendRange, const FVector2d& InAfterBlendRange);
	
/**
 * Blend values of -1 or 1 flatten or exaggerates valleys and hills on the function, respectively.  
 * @return The new Y value that the current key should have.
 */
TWEENINGUTILS_API double Blend_PushPull(double InBlendValue,
	const FVector2d& InBeforeBlendRange, const FVector2d& InCurrent, const FVector2d& InAfterBlendRange
	);
	
/**
 * Blend values of -1 or 1 gradually interpolate keys to the height of the BeforeBlendRange or AfterBlendRange, respectively, using linear interpolation.
 *
 * Similar to Blend_Ease, which uses a S-curve instead.
 * Keys are moved up and down using linear interpolation - which comparatively moves much more suddenly.
 * 
 * @return The new Y value that the current key should have.
 */
TWEENINGUTILS_API double Blend_Neighbor(double InBlendValue,
	const FVector2d& InBeforeBlendRange, const FVector2d& InCurrent, const FVector2d& InAfterBlendRange
	);

/**
 * Scales the current key relative to the unselected neighbor on the left (the key right before the blend range).
 *
 * NewY = InCurrent.Y + 2 * (InCurrent.Y - InNeighbor.Y) * InBlendValue, where InNeighbor is InBeforeBlendRange.
 * The key 'scales' toward and past the neighbor as the slider moves left: 0 leaves the key untouched, a blend of
 * -0.5 lands exactly on the neighbor, and -1.0 overshoots to the neighbor's mirror (2*Neighbor - Current).
 * E.g. neighbor 10, current 20: a blend of -0.5 gives 10 and -1.0 gives 0.
 *
 * @return The new Y value that the current key should have.
 */
TWEENINGUTILS_API double Blend_ScaleFromNeighborLeft(double InBlendValue,
	const FVector2d& InBeforeBlendRange, const FVector2d& InCurrent
	);

/**
 * Scales the current key relative to the unselected neighbor on the right (the key right after the blend range).
 *
 * NewY = InCurrent.Y + 2 * (InNeighbor.Y - InCurrent.Y) * InBlendValue, where InNeighbor is InAfterBlendRange.
 * Mirror of Blend_ScaleFromNeighborLeft: a blend of +0.5 lands on the right neighbor and +1.0 overshoots to its mirror.
 *
 * @return The new Y value that the current key should have.
 */
TWEENINGUTILS_API double Blend_ScaleFromNeighborRight(double InBlendValue,
	const FVector2d& InCurrent, const FVector2d& InAfterBlendRange
	);

/**
 * Blend values of -1 or 1 uniformly shift all keys down or up such that the left-most or right-most keys match up with the
 * key before or after the blend range, respectively.
 * 
 * @return The new Y value that the current key should have.
 */
TWEENINGUTILS_API double Blend_Relative(double InBlendValue, 
	const FVector2d& InBeforeBlendRange, const FVector2d& InFirstBlended,
	const FVector2d& InCurrent,
	const FVector2d& InLastBlended, const FVector2d& InAfterBlendRange
	);
	
/**
 * Blend values of -1 or 1 gradually interpolate keys to the height of the BeforeBlendRange or AfterBlendRange, respectively, using a smooth S curve.
 * @return The new Y value that the current key should have.
 */
TWEENINGUTILS_API double Blend_Ease(double InBlendValue,
	const FVector2d& InBeforeBlendRange, const FVector2d& InCurrent, const FVector2d& InAfterBlendRange
	);

/**
 * S-curve (ease-in, ease-out) position blend: reshapes the blended keys so their values follow a smooth path from
 * the first key to the last key of the selection.
 *
 * For a key at normalized X position Ratio in [0,1], the ideal value is Lerp(First.Y, Last.Y, Shape(Ratio)), where
 * Shape() is the easing curve selected by Tweening.EasyEase.CurveMode (default: a smooth S-curve - slow at both ends,
 * fast in the middle). The blend magnitude controls how far each key is pulled toward that ideal:
 *   - |InBlendValue| == 0: no change.
 *   - |InBlendValue| == 1: keys snap fully onto the curve between the endpoints.
 * The slider's sign picks the curve direction:
 *   - InBlendValue > 0: ease-in/ease-out (S-curve) - slow at both ends, fast in the middle.
 *   - InBlendValue < 0: the inverse "anti-ease" - fast at both ends, slow in the middle.
 *
 * Curve shape is selected by Tweening.EasyEase.CurveMode (0 = Linear, 1 = Ease-in-out S-curve [default],
 * 2 = Ease-in, 3 = Ease-out); steepness is driven by Tweening.EasyEase.SCurveSlope.
 *
 * @return The new Y value that the current key should have.
 */
TWEENINGUTILS_API double Blend_EasyEase(double InBlendValue,
	const FVector2d& InFirstInBlendRange, const FVector2d& InCurrent, const FVector2d& InLastInBlendRange
	);

/**
 * Blends each key's Y onto the line defined by the slope of the two keys on one side of the contiguous range.
 *
 * Slope is computed from raw key positions (no stored tangents): slope = (Y_b - Y_a) / (X_b - X_a).
 *  - InBlendValue > 0: target Y = LeftLine(InCurrent.X), where LeftLine passes through InPrev with slope from (InPrevPrev, InPrev).
 *  - InBlendValue < 0: target Y = RightLine(InCurrent.X), where RightLine passes through InNext with slope from (InNext, InNextNext).
 *  - InBlendValue == 0: no change.
 * If one side has fewer than two reference keys (TOptional unset, or X-tie), the algorithm falls back to using the opposite
 * side's line for both signs. If neither side has two keys, returns InCurrent.Y unchanged.
 *
 * The "no keys selected" workflow inserts a key at the scrub time and treats it as a single-key contiguous range.
 * Because the line is evaluated at InCurrent.X regardless of whether that X is inside or outside the source-side key range,
 * the function naturally extrapolates past existing keys (e.g. with keys at (5,50)-(10,100), a new key at X=15 lands at Y=150).
 *
 * @return The new Y value that the current key should have.
 */
TWEENINGUTILS_API double Blend_BlendToTrajectory(double InBlendValue,
	const FVector2d& InCurrent,
	const TOptional<FVector2d>& InPrevPrev, const TOptional<FVector2d>& InPrev,
	const TOptional<FVector2d>& InNext, const TOptional<FVector2d>& InNextNext
	);

/**
 * Blend values of -1 or 1, push adjacent blended keys further together or apart, respectively. -1 averages keys out while 1 increases jumps.
 * Softens the curve or makes it harsh. Smooth is useful for softening noise, as found in mocap animations.
 * @return The new Y value that the current key should have.
 */
TWEENINGUTILS_API double Blend_SmoothRough(double InBlendValue, 
	const FVector2d& InBeforeCurrent, const FVector2d& InCurrent, const FVector2d& InAfterCurrent
	);

/**
 * Effectively shifts the curve to the left and right without actually changing the keys' X values: the Y values are recomputed to achieve the shift.
 *
 * Blend values of -1 or 1 shift the range a period to the left or right, respectively; the period is in (InFirstBlendedX, InLastBlendedX).
 * For example, imagine the keys formed a sin wave: a blend value of 0.5 would effectively make it cos wave.
 *
 * @param InBlendValue The blend value in [-1,1] that determines the shift amount (relative to InLastBlendedX - InFirstBlendedX).
 * @param InCurrent The value of the current key to blend
 * @param InFirstBlended The minimum of all keys being blended
 * @param InLastBlended The maximum X of all keys being blended
 * @param InEvaluate Evaluates the function to shift. Must handle any X value: keys shifted past the blended range are
 *	sampled from the surrounding animation, and past the curve's own bounds it is the curve's extrapolation that answers.
 *
 * @return The new Y value that the current key should have.
 */
TWEENINGUTILS_API double Blend_OffsetTime(
	double InBlendValue, const FVector2d& InCurrent,
	const FVector2d& InFirstBlended, const FVector2d& InLastBlended,
	const TFunctionRef<double(double X)>& InEvaluate
	);

/**
 * "Offset" blends share the shape NewY = InCurrent.Y + InBlendValue * OffsetFunction(InFrameNumber): the current key's
 * value is displaced by an offset that depends only on the key's (display) frame number, scaled by the blend value.
 * Blend_ToNoise and Blend_ToWave only differ in the OffsetFunction (Perlin noise vs. a sinusoid).
 */

/**
 * Offsets the current key's Y by Perlin noise sampled at the key's frame number.
 *
 * Result = InCurrent.Y + InBlendValue * InAmplitude * PerlinNoise1D(InFrameNumber * InFrequency + InSeedOffset).
 * FMath::PerlinNoise1D returns a value in ~[-1, 1] and is 0 at integer inputs, so callers should pass a non-integer
 * InSeedOffset (re-rolled per drag) both to vary the pattern between drags and to keep samples off the integer lattice.
 *
 * @param InBlendValue  Blend value in [-1, 1] scaling the noise. 0 = no change.
 * @param InCurrent     The current key being blended (only its Y is used as the base value).
 * @param InFrameNumber The current key's time expressed as a (display) frame number.
 * @param InFrequency   Multiplier on InFrameNumber controlling how quickly the noise varies between frames.
 * @param InAmplitude   Maximum offset (at |InBlendValue| == 1 and noise == 1).
 * @param InSeedOffset  Per-drag random offset into the noise field.
 * @return The new Y value that the current key should have.
 */
TWEENINGUTILS_API double Blend_ToNoise(double InBlendValue, const FVector2d& InCurrent,
	double InFrameNumber, double InFrequency, double InAmplitude, double InSeedOffset
	);

/**
 * Offsets the current key's Y along a sinusoid sampled at the key's frame number.
 *
 * Result = InCurrent.Y + InBlendValue * InAmplitude * sin(2*PI * InFrameNumber / InPeriodFrames + InFrequencyOffset).
 *
 * @param InBlendValue       Blend value in [-1, 1] scaling the wave. 0 = no change.
 * @param InCurrent          The current key being blended (only its Y is used as the base value).
 * @param InFrameNumber      The current key's time expressed as a (display) frame number.
 * @param InPeriodFrames     The wave period in frames (e.g. 0.25s converted to frames). No change if <= 0.
 * @param InFrequencyOffset  Phase offset added to the sine argument, in radians.
 * @param InAmplitude        Maximum offset (at |InBlendValue| == 1 and sine == 1).
 * @return The new Y value that the current key should have.
 */
TWEENINGUTILS_API double Blend_ToWave(double InBlendValue, const FVector2d& InCurrent,
	double InFrameNumber, double InPeriodFrames, double InFrequencyOffset, double InAmplitude
	);
}
