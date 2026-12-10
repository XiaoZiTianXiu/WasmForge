// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Transcoder/TmvMediaTranscodeTransformLayout.h"

#include "Math/UnrealMathUtility.h"
#include "Transcoder/TmvMediaTranscodeJob.h"

namespace UE::TmvMedia
{
	namespace TransformLayout
	{
		bool IsInRange(const FIntPoint& InSize)
		{
			return InSize.X > 0 && InSize.Y > 0 && InSize.X <= MaxTransformDimension && InSize.Y <= MaxTransformDimension;
		}

		/** Rounds to 3 decimals, as the plan's offsets are written. */
		double AsWritten(double InValue)
		{
			return FMath::RoundToDouble(InValue * 1000.0) / 1000.0;
		}

		/** Where the box goes on the canvas. A box this far out is off the canvas either way; the bound keeps it in int32. */
		int32 PlaceBox(int32 InCanvasSize, int32 InBoxSize, double InOffset)
		{
			constexpr double MaxDistance = 4.0 * MaxTransformDimension;
			const double Origin = FMath::TruncToDouble((InCanvasSize - InBoxSize) / 2.0 + AsWritten(InOffset));
			return static_cast<int32>(FMath::Clamp(Origin, -MaxDistance, MaxDistance));
		}

	}

	bool ResolveTransformLayout(const FTmvMediaTranscodeTransform& InTransform, const FIntPoint& InSourceSize, FTranscodeTransformLayout& OutLayout, FString* OutError)
	{
		using namespace TransformLayout;

		auto Fail = [OutError](const FString& InReason)
		{
			if (OutError)
			{
				*OutError = InReason;
			}
			return false;
		};

		if (InSourceSize.X <= 0 || InSourceSize.Y <= 0)
		{
			return Fail(FString::Printf(TEXT("Invalid source size %dx%d."), InSourceSize.X, InSourceSize.Y));
		}

		FTranscodeTransformLayout Layout;
		Layout.SourceSize = InSourceSize;

		// A crop made from a stale size must not read outside the source.
		Layout.CropOrigin.X = FMath::Clamp(InTransform.CropOrigin.X, 0, InSourceSize.X - 1);
		Layout.CropOrigin.Y = FMath::Clamp(InTransform.CropOrigin.Y, 0, InSourceSize.Y - 1);
		const FIntPoint Available = InSourceSize - Layout.CropOrigin;
		Layout.CropSize.X = InTransform.CropSize.X > 0 ? FMath::Min(InTransform.CropSize.X, Available.X) : Available.X;
		Layout.CropSize.Y = InTransform.CropSize.Y > 0 ? FMath::Min(InTransform.CropSize.Y, Available.Y) : Available.Y;

		Layout.LayerSize.X = InTransform.LayerSize.X > 0 ? InTransform.LayerSize.X : Layout.CropSize.X;
		Layout.LayerSize.Y = InTransform.LayerSize.Y > 0 ? InTransform.LayerSize.Y : Layout.CropSize.Y;
		if (!IsInRange(Layout.LayerSize))
		{
			return Fail(FString::Printf(TEXT("Layer size %dx%d is outside 1..%d."), Layout.LayerSize.X, Layout.LayerSize.Y, MaxTransformDimension));
		}

		if (!FMath::IsFinite(InTransform.RotationDegrees) || !FMath::IsFinite(InTransform.Offset.X) || !FMath::IsFinite(InTransform.Offset.Y))
		{
			return Fail(TEXT("The transform has a non-finite rotation or offset."));
		}

		const double Degrees = FMath::Fmod(InTransform.RotationDegrees, 360.0);
		const double Turns = Degrees / 90.0;
		if (Turns == FMath::RoundToDouble(Turns))
		{
			const int32 QuarterTurns = ((static_cast<int32>(Turns) % 4) + 4) % 4;
			constexpr int32 SinByTurn[4] = { 0, 1, 0, -1 };
			constexpr int32 CosByTurn[4] = { 1, 0, -1, 0 };
			Layout.Sin = SinByTurn[QuarterTurns];
			Layout.Cos = CosByTurn[QuarterTurns];
			Layout.BoxSize = (QuarterTurns % 2 == 1) ? FIntPoint(Layout.LayerSize.Y, Layout.LayerSize.X) : Layout.LayerSize;
		}
		else
		{
			const double Radians = FMath::RoundToDouble(FMath::DegreesToRadians(Degrees) * 1.0e8) / 1.0e8;
			Layout.Sin = static_cast<float>(FMath::Sin(Radians));
			Layout.Cos = static_cast<float>(FMath::Cos(Radians));
			const double Width = Layout.LayerSize.X;
			const double Height = Layout.LayerSize.Y;
			Layout.BoxSize.X = FMath::Max(1, FMath::FloorToInt32(Width * FMath::Abs(Layout.Cos) + Height * FMath::Abs(Layout.Sin) + 0.5));
			Layout.BoxSize.Y = FMath::Max(1, FMath::FloorToInt32(Width * FMath::Abs(Layout.Sin) + Height * FMath::Abs(Layout.Cos) + 0.5));
		}

		// Two pixels of slack for the rounding of a layer that was scaled to fit the cap before it was turned.
		if (Layout.BoxSize.X > MaxTransformDimension + 2 || Layout.BoxSize.Y > MaxTransformDimension + 2)
		{
			return Fail(FString::Printf(TEXT("The rotated layer (%dx%d) exceeds %d pixels."), Layout.BoxSize.X, Layout.BoxSize.Y, MaxTransformDimension));
		}

		Layout.CanvasSize.X = InTransform.CanvasSize.X > 0 ? InTransform.CanvasSize.X : Layout.BoxSize.X;
		Layout.CanvasSize.Y = InTransform.CanvasSize.Y > 0 ? InTransform.CanvasSize.Y : Layout.BoxSize.Y;
		if (!IsInRange(Layout.CanvasSize))
		{
			return Fail(FString::Printf(TEXT("Canvas size %dx%d is outside 1..%d."), Layout.CanvasSize.X, Layout.CanvasSize.Y, MaxTransformDimension));
		}

		Layout.BoxOrigin.X = PlaceBox(Layout.CanvasSize.X, Layout.BoxSize.X, InTransform.Offset.X);
		Layout.BoxOrigin.Y = PlaceBox(Layout.CanvasSize.Y, Layout.BoxSize.Y, InTransform.Offset.Y);

		Layout.bFlipHorizontal = InTransform.bFlipHorizontal;
		Layout.bFlipVertical = InTransform.bFlipVertical;
		Layout.BackgroundColor = InTransform.BackgroundColor;

		OutLayout = Layout;
		return true;
	}
}
