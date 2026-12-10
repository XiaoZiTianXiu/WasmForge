// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Templates/SharedPointerFwd.h"

#include <type_traits>

class FString;
class FText;
class FUICommandInfo;
struct FLinearColor;
struct FSlateBrush;
template<typename T> struct TOptional;

/** The following just contains some utils that is common in UI code. Tools can opt for their own description but using this helps with consistency. */
namespace UE::TweeningUtilsEditor
{
/** Util enum which is useful for UI code to abstract functions.*/
enum class EBlendFunction : uint8
{
	// Simple blends, i.e. signature: double(const FKeyBlendInfo&).
	BlendNeighbor,
	PushPull,
	BlendEase,
	ControlsToTween,
	BlendRelative,
	SmoothRough,

	// Complex blends
	TimeOffset,

	// Anchors both ends and re-positions blended keys onto an ease-in/ease-out S-curve.
	EasyEase,

	// Blends keys onto the line defined by the slope of the two keys before (+) or after (-) the contiguous range.
	BlendToTrajectory,

	// Offsets each blended key by Perlin noise sampled at the key's frame number (a fresh random seed each drag).
	BlendToNoise,

	// Offsets each blended key along a sinusoid sampled at the key's frame number.
	BlendToWave,

	// Blends the selected keys (or all drawn curves, if none are selected) toward their buffered curves.
	BlendToBuffer,

	// Scales each selected key toward and past the unselected neighbor on its left or right (lands on the neighbor at
	// half strength, overshoots to its mirror at full strength).
	ScaleFromNeighborLeft,
	ScaleFromNeighborRight,

	// Blends Control Rig controls toward their mirrored pose (Control Rig only - the generic curve editor has no rig to mirror).
	BlendToMirror,

	// Steps for adding a new function:
	// 1. Add the function to KeyBlendingFunctions.h (consider splitting implementation to KeyBlendingFunctions_[YourFunc].cpp).
	// 2. Extend this enum
	// 3. Extend FTweeningUtilsCommands with another command
	// 4. Extend FTweeningUtilsStyle with color, command style, and icon.
	// 5. Update GetFunctionData in KeyBlendingAbstraction.cpp
	// Done. Every system using the below functions will be up to date.
	//
	// Once you extend this  enum, you cannot miss the required steps as they're all guarded by static_asserts. If it compiles, you did everything.
	// Make sure you add static_assert(static_cast<int32>(EBlendFunction::Num) == x, "Instruction");, if you add additional steps in the future!

	// Add new entries above.
	Num
};

/** @return Converts InFunction to a string */
TWEENINGUTILSEDITOR_API FString BlendFunctionToString(EBlendFunction InFunction);
/** @return The EBlendFunction encoded by InString. */
TWEENINGUTILSEDITOR_API TOptional<EBlendFunction> LexBlendFunction(const FString& InString);

/** @return The command that is used to select the function in most UI. */
TWEENINGUTILSEDITOR_API TSharedPtr<FUICommandInfo> GetCommandForBlendFunction(EBlendFunction InFunction);
/** @return The un-tinted icon to display the function in the UI with */
TWEENINGUTILSEDITOR_API	const FSlateBrush* GetUntintedIconForTweenFunction(EBlendFunction InFunction);
/** @return The color that represents the function in the UI */
TWEENINGUTILSEDITOR_API FLinearColor GetTintColorForTweenFunction(EBlendFunction InFunction);
	
/** @return The full label to display in the function with, e.g. "Push / Pull" */
TWEENINGUTILSEDITOR_API	FText GetLabelForBlendFunction(EBlendFunction InFunction);
/** @return The short label to display in the function with, e.g. "PP" (for Push / Pull) */
TWEENINGUTILSEDITOR_API	FText GetAbbreviationForBlendFunction(EBlendFunction InFunction);
/** @return The description of the function */
TWEENINGUTILSEDITOR_API	FText GetDescriptionForBlendFunction(EBlendFunction InFunction);

/**
 * Which neighbor key single-key tangent flattening pivots around for a blend function.
 * @see TTangentFlatteningTweenProxy, GetTangentFlattenSideForBlendFunction
 */
enum class ETweenTangentFlattenSide : uint8
{
	/** Pivot toward the left neighbor when the blend value is negative, the right neighbor when positive (default). */
	FollowBlendSign,
	/** Always pivot toward the left neighbor, regardless of the blend value's sign. */
	Left,
	/** Always pivot toward the right neighbor, regardless of the blend value's sign. */
	Right
};

/**
 * @return The neighbor that single-key tangent flattening should pivot around for InFunction.
 * The "Scale From Neighbor" tweens always reference one fixed neighbor, so their tangents flatten toward that same
 * neighbor regardless of the drag direction; every other function follows the blend value's sign.
 */
constexpr ETweenTangentFlattenSide GetTangentFlattenSideForBlendFunction(EBlendFunction InFunction)
{
	static_assert(
		static_cast<int32>(EBlendFunction::Num) == 15,
		"Decide which neighbor the newly added blend function should flatten tangents toward."
		);

	switch (InFunction)
	{
	case EBlendFunction::ScaleFromNeighborLeft:		return ETweenTangentFlattenSide::Left;
	case EBlendFunction::ScaleFromNeighborRight:	return ETweenTangentFlattenSide::Right;
	default:										return ETweenTangentFlattenSide::FollowBlendSign;
	}
}

/** Iterates through all blend function types. */
template<typename TCallback> requires std::is_invocable_v<TCallback, EBlendFunction>
void ForEachBlendFunction(TCallback&& InCallback);
	
enum class EBreakBehavior : uint8 { Continue, Break };
/** Iterates through all blend function types with the ability to break. */
template<typename TCallback> requires std::is_invocable_r_v<EBreakBehavior, TCallback, EBlendFunction>
void ForEachBlendFunctionBreakable(TCallback&& InCallback);
}

namespace UE::TweeningUtilsEditor
{
template<typename TCallback> requires std::is_invocable_v<TCallback, EBlendFunction>
void ForEachBlendFunction(TCallback&& InCallback)
{
	ForEachBlendFunctionBreakable([&InCallback](EBlendFunction BlendFunction)
	{
		InCallback(BlendFunction); return EBreakBehavior::Continue;
	});
}
template<typename TCallback> requires std::is_invocable_r_v<EBreakBehavior, TCallback, EBlendFunction>
void ForEachBlendFunctionBreakable(TCallback&& InCallback)
{
	for (int32 Index = 0; Index < static_cast<int32>(EBlendFunction::Num); ++Index)
	{
		if (InCallback(static_cast<EBlendFunction>(Index)) == EBreakBehavior::Break)
		{
			break;
		}
	}
}
}