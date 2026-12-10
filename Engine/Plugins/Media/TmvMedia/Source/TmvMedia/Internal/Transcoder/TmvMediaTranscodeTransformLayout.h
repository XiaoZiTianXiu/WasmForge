// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"

#define UE_API TMVMEDIA_API

struct FTmvMediaTranscodeTransform;

namespace UE::TmvMedia
{
	/** Largest frame size, in either dimension, a transform may produce or allocate. */
	inline constexpr int32 MaxTransformDimension = 16384;

	/** A transform resolved against a source size: every zero size filled in, and where the rotated layer lands. */
	struct FTranscodeTransformLayout
	{
		FIntPoint SourceSize = FIntPoint::ZeroValue;
		FIntPoint CropOrigin = FIntPoint::ZeroValue;
		FIntPoint CropSize = FIntPoint::ZeroValue;
		FIntPoint LayerSize = FIntPoint::ZeroValue;

		/** Bounding box of the rotated layer. */
		FIntPoint BoxSize = FIntPoint::ZeroValue;

		/** Top-left corner of the rotated layer's box on the canvas. */
		FIntPoint BoxOrigin = FIntPoint::ZeroValue;

		FIntPoint CanvasSize = FIntPoint::ZeroValue;

		/** Sine and cosine of the clockwise rotation; exact at multiples of 90 degrees. */
		double Sin = 0.0;
		double Cos = 1.0;

		bool bFlipHorizontal = false;
		bool bFlipVertical = false;
		FLinearColor BackgroundColor = FLinearColor::Black;
	};

	/**
	 * Resolves a transform for a source of the given size.
	 *
	 * A free rotation's box is sized the way ffmpeg's rotate filter sizes it (from single-precision sine and cosine of
	 * the angle rounded to 8 decimals, plus half a pixel), and offsets are read to 3 decimals, so a plan drawn by
	 * either renderer lands on the same pixels.
	 *
	 * @return false, with a reason, when a size is out of range.
	 */
	UE_API bool ResolveTransformLayout(const FTmvMediaTranscodeTransform& InTransform, const FIntPoint& InSourceSize, FTranscodeTransformLayout& OutLayout, FString* OutError = nullptr);
}

#undef UE_API
