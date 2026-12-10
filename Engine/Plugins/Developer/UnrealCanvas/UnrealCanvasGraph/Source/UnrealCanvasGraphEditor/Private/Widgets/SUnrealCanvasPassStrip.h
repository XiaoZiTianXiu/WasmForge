// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

DECLARE_DELEGATE_OneParam(FUnrealCanvasOnPassPicked, const FString& /*PassId*/);

/**
 * The tabs that choose which picture of a multi-picture result is on screen: Beauty / Depth / Normal.
 *
 * One widget for both surfaces that need it -- the node body, where it sits over the bottom of the
 * picture, and the maximized header, where there is a row for it -- because a node tile and its
 * maximized view showing different passes is exactly the disagreement this editor keeps designing
 * out. Which passes exist, and which one is current, are decided by the caller
 * (`UnrealCanvasResultPasses` + `FUnrealCanvasViewStateStore`); this only draws them.
 *
 * Nothing here knows what an Unreal Render is. A result with several image files gets tabs, whatever
 * produced it -- which is the capability rule the rest of the editor follows, and it means the next
 * multi-pass generator needs no change.
 */
class SUnrealCanvasPassStrip : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasPassStrip) {}

		/** In producer order. Fewer than two and the caller should not be building this at all --
		 *  a single tab is a control that can only re-select what is already selected. */
		SLATE_ARGUMENT(TArray<FString>, PassIds)

		/** The one to draw as current. Empty means the first, which is what an unset selection shows. */
		SLATE_ARGUMENT(FString, ActivePass)

		/** Fired only for a pass that is not already current, so a caller can rebuild unconditionally. */
		SLATE_EVENT(FUnrealCanvasOnPassPicked, OnPassPicked)

	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	TArray<FString> PassIds;
	FString ActivePass;
	FUnrealCanvasOnPassPicked OnPassPicked;
};
