// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Vector2D.h"

namespace UE::Composite
{
/**
 * Evaluated transform shared by rendering and editor tools. UVs are Y-down; properties are Y-up.
 * OutputUVToInputUV matches the sampling chain in CompositeTransform2D.usf. Frame space is the
 * intermediate isotropic space before sampling scale, used for editor scale-anchor compensation.
 * Contains values only: no UObject, viewport, or editor dependencies.
 */
struct FTransform2D
{
	/** Normalized rotation and scale pivot in Y-up property coordinates. */
	FVector2f Pivot = FVector2f(0.5f, 0.5f);

	/** Per-axis sampling scale; magnitudes above one shrink the image, and negative values mirror it. */
	FVector2f ScaleUV = FVector2f::One();

	/** Sampling rotation in radians, equal to the negative of the pass's display rotation converted to radians. */
	float RotationRadians = 0.0f;

	/** Normalized output translation in Y-up property coordinates. */
	FVector2f Translation = FVector2f::ZeroVector;

	/** Positive width-to-height ratio used for rotation and frame-space aspect correction. */
	float AspectRatio = 1.0f;

	/** Return the pivot in Y-down UV coordinates, without translation. */
	FVector2f GetUVPivot() const { return FVector2f(Pivot.X, 1.0f - Pivot.Y); }

	/** Return the translated pivot in Y-down output UV coordinates. */
	FVector2f GetOutputUVPivot() const { return GetUVPivot() + FVector2f(Translation.X, -Translation.Y); }

	/** Map output UVs to pivot-relative, aspect-corrected frame space before applying sampling scale. */
	FVector2f OutputUVToFrameSpace(const FVector2f& UV) const
	{
		return OutputUVToFrameSpace(UV, Translation);
	}

	/** Map output UVs to frame space using an explicit Y-up translation instead of the stored translation. */
	FVector2f OutputUVToFrameSpace(const FVector2f& UV, const FVector2f& UserTranslation) const
	{
		FVector2f Frame = UV - FVector2f(UserTranslation.X, -UserTranslation.Y) - GetUVPivot();
		Frame.Y /= AspectRatio;
		float Sin, Cos;
		FMath::SinCos(&Sin, &Cos, RotationRadians);
		return FVector2f(Frame.X * Cos - Frame.Y * Sin, Frame.X * Sin + Frame.Y * Cos);
	}

	/** Map a frame-space displacement to output UVs without adding pivot or translation offsets. */
	FVector2f FrameDeltaToOutputDelta(const FVector2f& Delta) const
	{
		float Sin, Cos;
		FMath::SinCos(&Sin, &Cos, -RotationRadians);
		return FVector2f(Delta.X * Cos - Delta.Y * Sin, (Delta.X * Sin + Delta.Y * Cos) * AspectRatio);
	}

	/** Map output UVs to input sampling UVs using the shader's translation, rotation, and scale order. */
	FVector2f OutputUVToInputUV(const FVector2f& UV) const
	{
		FVector2f Input = OutputUVToFrameSpace(UV) * ScaleUV;
		Input.Y *= AspectRatio;
		return Input + GetUVPivot();
	}

	/** Invert the sampling transform; near-zero scale axes map to zero displacement in frame space. */
	FVector2f InputUVToOutputUV(const FVector2f& UV) const
	{
		FVector2f Frame = UV - GetUVPivot();
		Frame.Y /= AspectRatio;
		// Preserve the editor's degenerate-axis fallback, including signed scales used for mirroring.
		Frame.X = FMath::Abs(ScaleUV.X) > UE_KINDA_SMALL_NUMBER ? Frame.X / ScaleUV.X : 0.0f;
		Frame.Y = FMath::Abs(ScaleUV.Y) > UE_KINDA_SMALL_NUMBER ? Frame.Y / ScaleUV.Y : 0.0f;
		return FrameDeltaToOutputDelta(Frame) + GetOutputUVPivot();
	}
};
} // namespace UE::Composite
