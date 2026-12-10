// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/** Widget for displaying a class 'pill' icon */
class SClassPill : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SClassPill) : _ColorOverride(0, 0, 0, 0), _HeightOverride(0), _WidthOverride(0) {}
		/** The class for the pill */
		SLATE_ARGUMENT(FString, ClassName)
		/** The desired color for the pill, if not automatically generated */
		SLATE_ARGUMENT(FColor, ColorOverride)
		/** The desired height for the pill */
		SLATE_ARGUMENT(float, HeightOverride)
		/** The desired width for the pill */
		SLATE_ARGUMENT(float, WidthOverride)
	SLATE_END_ARGS()

public:
	/** Construct this widget */
	void Construct(const FArguments& InArgs);

	/** The custom OnPaint handler necessary because we want to draw a circle */
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:

	/** The Color for the pill */
	FColor Color;

	/** The desired widget width, either default or overridden */
	float DesiredWidth;

	/** The desired widget height, either default or overridden */
	float DesiredHeight;
};