// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Templates/SharedPointer.h"
#include "PropertyEditorDelegates.h"

class FAvaLevelViewportComponentTransformDetails;
class SAvaLevelViewportFrame;
class SHorizontalBox;
class SWidgetSwitcher;

class SAvaLevelViewportStatusBarTransformSettings : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAvaLevelViewportStatusBarTransformSettings) {}
	SLATE_END_ARGS()
	void Construct(const FArguments& InArgs, TSharedPtr<SAvaLevelViewportFrame> InViewportFrame);

	TSharedPtr<SAvaLevelViewportFrame> GetViewportFrameWeak() const { return ViewportFrameWeak.Pin(); }

	//~ Begin SWidget
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	//~ End SWidget

protected:
	TWeakPtr<SAvaLevelViewportFrame> ViewportFrameWeak;
	TSharedPtr<FAvaLevelViewportComponentTransformDetails> TransformDetails;
	TSharedPtr<SWidgetSwitcher> Switcher;
	TArray<FPropertyRowExtensionButton> KeyframeButtons;

	TSharedRef<SHorizontalBox> CreateLocationWidgets();
	TSharedRef<SHorizontalBox> CreateRotationWidgets();
	TSharedRef<SHorizontalBox> CreateScaleWidgets();

	void CreateKeyframeButtons();
	void UpdateKeyframeButtons();

	bool IsResetLocationEnabled() const;
	FSlateColor GetResetLocationColor() const;
	FReply OnResetLocationClicked();

	bool IsResetRotationEnabled() const;
	FSlateColor GetResetRotationColor() const;
	FReply OnResetRotationClicked();

	bool IsResetScaleEnabled() const;
	FSlateColor GetResetScaleColor() const;
	FReply OnResetScaleClicked();

	bool IsKeyframeEnabled(int32 InButtonIndex) const;
	const FSlateBrush* GetKeyframeIcon(int32 InButtonIndex) const;
	FText GetKeyframeToolTip(int32 InButtonIndex) const;
	FReply OnKeyframeClicked(int32 InButtonIndex);
};