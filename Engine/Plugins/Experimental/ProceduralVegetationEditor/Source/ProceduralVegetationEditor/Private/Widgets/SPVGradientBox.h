// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Widgets/SCompoundWidget.h"

class SPVGradientBox : public SCompoundWidget
{
	SLATE_BEGIN_ARGS(SPVGradientBox) {}
		SLATE_ARGUMENT(float, BoxSize)
	SLATE_END_ARGS()

public:
	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	                      FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
	                      bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
	
private:
	float BoxSize = 0.0f;
	
	TArray<FSlateGradientStop> GradientStops;
};
