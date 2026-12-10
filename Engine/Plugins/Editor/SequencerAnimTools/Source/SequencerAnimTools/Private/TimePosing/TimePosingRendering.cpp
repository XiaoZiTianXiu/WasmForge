// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TimePosing/TimePosingRendering.h"

#include "HAL/IConsoleManager.h"
#include "TimePosing/TimePosingData.h"
#include "TimePosing/TimePosingSettings.h"
#include "TimePosing/TimePosingTool.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"

namespace UE::AIE::TimePosing::Private
{
	/** Width of an anchor bar in local pixels. */
	static constexpr float AnchorBarWidth = 3.0f;

	/** Gradient stops per falloff band for curved falloffs (Linear needs only its two end stops). */
	static constexpr int32 CurvedFalloffStops = 33;

	static float GBandOpacity = 0.75f;
	static FAutoConsoleVariableRef CVarBandOpacity(
		TEXT("TimePosing.BandOpacity"),
		GBandOpacity,
		TEXT("Opacity of the Time Posing band on the timelines: the full-weight band, and the falloff at full weight (scaled by the weight). Default 0.75."));

	static float GetBandOpacity()
	{
		return FMath::Clamp(GBandOpacity, 0.0f, 1.0f);
	}

	static void DrawAnchorBar(
		const FTimePosingPaintContext& InCtx,
		double LocalX,
		bool bHighlighted,
		int32 LayerId)
	{
		const float HalfWidth = AnchorBarWidth * 0.5f;
		const FVector2D BarSize(AnchorBarWidth, InCtx.Geometry.GetLocalSize().Y);
		const FVector2D BarOffset(LocalX - HalfWidth, 0.0);

		const FLinearColor BarColor = bHighlighted
			? FMath::Lerp(InCtx.FalloffColor, FLinearColor::White, 0.35f).CopyWithNewOpacity(1.0f)
			: InCtx.FalloffColor.CopyWithNewOpacity(0.9f);

		const FGeometry BarGeometry = InCtx.Geometry.MakeChild(BarSize, FSlateLayoutTransform(BarOffset));

		FSlateDrawElement::MakeBox(
			*InCtx.DrawElements,
			LayerId,
			BarGeometry.ToPaintGeometry(),
			FAppStyle::GetBrush(TEXT("WhiteBrush")),
			InCtx.DrawEffects,
			BarColor);
	}

	/** Falloff color with alpha = falloff weight x band opacity, sampled along the band so curved falloffs match ComputeWeight. */
	static void DrawFalloffGradient(
		const FTimePosingPaintContext& InCtx,
		double LeftX,
		double RightX,
		bool bAscending,
		int32 LayerId)
	{
		if (RightX - LeftX <= 0.0)
		{
			return;
		}

		const FVector2D Size(RightX - LeftX, InCtx.Geometry.GetLocalSize().Y);
		const FVector2D Offset(LeftX, 0.0);
		const FGeometry GradientGeometry = InCtx.Geometry.MakeChild(Size, FSlateLayoutTransform(Offset));

		const UTimePosingSettings* Settings = GetDefault<UTimePosingSettings>();
		const bool bLinear = !Settings || Settings->Falloff == ETimePosingFalloff::Linear;
		const int32 NumStops = bLinear ? 2 : CurvedFalloffStops;
		const float Opacity = GetBandOpacity();

		TArray<FSlateGradientStop> Stops;
		Stops.Reserve(NumStops);
		for (int32 StopIndex = 0; StopIndex < NumStops; ++StopIndex)
		{
			// Alpha runs 0 at the far anchor to 1 at the middle anchor.
			const double T = static_cast<double>(StopIndex) / static_cast<double>(NumStops - 1);
			const double Weight = UTimePosingData::EvaluateFalloff(bAscending ? T : 1.0 - T);
			Stops.Add(FSlateGradientStop(FVector2D(Size.X * T, 0.0), InCtx.FalloffColor.CopyWithNewOpacity(static_cast<float>(Weight) * Opacity)));
		}

		FSlateDrawElement::MakeGradient(
			*InCtx.DrawElements,
			LayerId,
			GradientGeometry.ToPaintGeometry(),
			MoveTemp(Stops),
			EOrientation::Orient_Vertical,
			InCtx.DrawEffects);
	}

	static void DrawFullWeightFill(
		const FTimePosingPaintContext& InCtx,
		double LeftX,
		double RightX,
		int32 LayerId)
	{
		if (RightX - LeftX <= 0.0)
		{
			return;
		}

		const FVector2D Size(RightX - LeftX, InCtx.Geometry.GetLocalSize().Y);
		const FVector2D Offset(LeftX, 0.0);
		const FGeometry FillGeometry = InCtx.Geometry.MakeChild(Size, FSlateLayoutTransform(Offset));

		FSlateDrawElement::MakeBox(
			*InCtx.DrawElements,
			LayerId,
			FillGeometry.ToPaintGeometry(),
			FAppStyle::GetBrush(TEXT("WhiteBrush")),
			InCtx.DrawEffects,
			InCtx.CenterColor.CopyWithNewOpacity(GetBandOpacity()));
	}
}

namespace UE::AIE::TimePosing
{
	FTimePosingPaintContext MakePaintContext(
		const FGeometry& InGeometry,
		FSlateWindowElementList& OutDrawElements,
		int32 InLayerId,
		ESlateDrawEffect InDrawEffects,
		TFunction<double(FFrameNumber)> InFrameToLocalPixelX)
	{
		FTimePosingPaintContext Ctx;
		Ctx.Geometry = InGeometry;
		Ctx.DrawElements = &OutDrawElements;
		Ctx.LayerId = InLayerId;
		Ctx.DrawEffects = InDrawEffects;
		Ctx.FrameToLocalPixelX = MoveTemp(InFrameToLocalPixelX);

		if (const UTimePosingSettings* Settings = GetDefault<UTimePosingSettings>())
		{
			Ctx.CenterColor = Settings->CenterColor;
			Ctx.FalloffColor = Settings->FalloffColor;
		}
		return Ctx;
	}

	void PaintBand(const FTimePosingPaintContext& InCtx, const UTimePosingData& InData)
	{
		using namespace UE::AIE::TimePosing::Private;

		if (InCtx.DrawElements == nullptr || !InCtx.FrameToLocalPixelX)
		{
			return;
		}

		const double FarLeftX     = InCtx.FrameToLocalPixelX(InData.FarLeft);
		const double MiddleLeftX  = InCtx.FrameToLocalPixelX(InData.MiddleLeft);
		const double MiddleRightX = InCtx.FrameToLocalPixelX(InData.MiddleRight);
		const double FarRightX    = InCtx.FrameToLocalPixelX(InData.FarRight);

		DrawFalloffGradient(InCtx, FarLeftX,     MiddleLeftX,  /*bAscending=*/true,  InCtx.LayerId);
		DrawFullWeightFill(InCtx,  MiddleLeftX,  MiddleRightX, InCtx.LayerId);
		DrawFalloffGradient(InCtx, MiddleRightX, FarRightX,    /*bAscending=*/false, InCtx.LayerId);
	}

	void PaintAnchors(const FTimePosingPaintContext& InCtx, const UTimePosingData& InData, const FTimePosingTool* InOptionalTool)
	{
		using namespace UE::AIE::TimePosing::Private;

		if (InCtx.DrawElements == nullptr || !InCtx.FrameToLocalPixelX)
		{
			return;
		}

		const TOptional<EAnchor> Dragging = InOptionalTool ? InOptionalTool->GetDraggingAnchor() : TOptional<EAnchor>();

		DrawAnchorBar(InCtx, InCtx.FrameToLocalPixelX(InData.FarLeft),     Dragging == EAnchor::FarLeft,     InCtx.LayerId);
		DrawAnchorBar(InCtx, InCtx.FrameToLocalPixelX(InData.MiddleLeft),  Dragging == EAnchor::MiddleLeft,  InCtx.LayerId);
		DrawAnchorBar(InCtx, InCtx.FrameToLocalPixelX(InData.MiddleRight), Dragging == EAnchor::MiddleRight, InCtx.LayerId);
		DrawAnchorBar(InCtx, InCtx.FrameToLocalPixelX(InData.FarRight),    Dragging == EAnchor::FarRight,    InCtx.LayerId);
	}
}
