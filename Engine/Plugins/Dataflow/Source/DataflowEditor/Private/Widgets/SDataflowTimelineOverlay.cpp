// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SDataflowTimelineOverlay.h"
#include "DataflowTimeSliderController.h"

int32 SDataflowTimelineOverlay::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& CullingRect, FSlateWindowElementList& DrawElements, int32 LayerId, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const
{
	FPaintViewAreaArgs PaintArgs;
	PaintArgs.bDisplayTickLines = bDisplayTickLines.Get();
	PaintArgs.bDisplayScrubPosition = bDisplayScrubPosition.Get();

	if (PaintPlaybackRangeArgs.IsSet())
	{
		PaintArgs.PlaybackRangeArgs = PaintPlaybackRangeArgs.Get();
	}

	if(TimeSliderController)
	{
		TimeSliderController->OnPaintViewArea(AllottedGeometry, CullingRect, DrawElements, LayerId, ShouldBeEnabled(bParentEnabled), PaintArgs);
	}

	return SCompoundWidget::OnPaint(Args, AllottedGeometry, CullingRect, DrawElements, LayerId, WidgetStyle, bParentEnabled);
}

