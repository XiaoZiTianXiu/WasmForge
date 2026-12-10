// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Math/Vector2D.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"

class FPaintArgs;
class FSlateRect;
class FSlateWindowElementList;
class FWidgetStyle;
struct FGeometry;
struct FMarkingMenuViewState;

/**
 * Paint-only overlay for an open marking menu. Meant to fill a window overlay slot and be hit-test invisible;
 * it draws nothing while the view state says the menu is hidden.
 */
class SMarkingMenu : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMarkingMenu) {}
		/** Read on every paint; the input session changes it without invalidating this widget. */
		SLATE_ARGUMENT(TSharedPtr<const FMarkingMenuViewState>, ViewState)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	//~ Begin SWidget
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
	//~ End SWidget

private:
	TSharedPtr<const FMarkingMenuViewState> ViewState;
};
