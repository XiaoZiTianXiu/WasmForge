// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once


#include "Animation/CurveSequence.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Widgets/SLeafWidget.h"


//
// SAIAssistantFadingThrobber
//
// A ring of uniformly sized dots whose opacity trails around the circle.
// Custom spinner for the connection widget.
//


class SAIAssistantFadingThrobber : public SLeafWidget
{
public:


	SLATE_BEGIN_ARGS(SAIAssistantFadingThrobber) :
		_PieceImage(FCoreStyle::Get().GetBrush("Throbber.CircleChunk.Small")),
		_NumPieces(8),
		_Period(0.9f),
		_Radius(8.0f),
		_MinOpacity(0.15f)
		{
		}
		SLATE_ARGUMENT(const FSlateBrush*, PieceImage)
		SLATE_ARGUMENT(int32, NumPieces)
		SLATE_ARGUMENT(float, Period)
		SLATE_ARGUMENT(float, Radius)
		// Opacity of the dimmest dot in the trail.
		SLATE_ARGUMENT(float, MinOpacity)
	SLATE_END_ARGS()


	void Construct(const FArguments& InArgs);

	/** @return Dot count after clamping, so a caller cannot paint an empty ring. */
	int32 GetNumPieces() const
	{
		return NumPieces;
	}


	virtual FVector2D ComputeDesiredSize(float) const override;

	virtual bool ComputeVolatility() const override;

	virtual int32 OnPaint(
		const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;


private:


	const FSlateBrush* PieceImage = nullptr;
	int32 NumPieces = 8;
	float Radius = 8.0f;
	float MinOpacity = 0.15f;
	FCurveSequence Sequence;
	FCurveHandle Curve;
};
