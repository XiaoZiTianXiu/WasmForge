// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/SCompoundWidget.h"
#include "Styling/SlateTypes.h"

/** Forward declarations */
struct FSlateDynamicImageBrush;
class SButton;

/** Widget for displaying a large thumbnail */
class SThumbnailLarge : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SThumbnailLarge) : _IsYou(false), _IsDeleted(false), _IsChecked(false) {}

		SLATE_ARGUMENT(FString, UserId)
		SLATE_ARGUMENT(FString, UserName)
		SLATE_ARGUMENT(FString, AssetClass)
		SLATE_ARGUMENT(FSlateColor, AssetColor)
		SLATE_ARGUMENT(FString, ThumbnailPath)
		SLATE_ARGUMENT(FDateTime, DateModified)
		SLATE_ARGUMENT(bool, IsYou)
		SLATE_ARGUMENT(bool, IsDeleted)
		SLATE_ATTRIBUTE(bool, IsLoaded)
		SLATE_ATTRIBUTE(bool, IsChecked)
		SLATE_ATTRIBUTE(bool, IsEnabledDiff)
		SLATE_ATTRIBUTE(bool, IsEnabledFocusViewport)
		SLATE_ATTRIBUTE(bool, IsEnabledFocusContentBrowser)
		SLATE_ATTRIBUTE(bool, IsEnabledFocusReferenceViewer)
		SLATE_ATTRIBUTE(bool, IsVisibleDiff)
		SLATE_ATTRIBUTE(bool, IsVisibleFocusViewport)
		SLATE_ATTRIBUTE(bool, IsVisibleFocusContentBrowser)
		SLATE_ATTRIBUTE(bool, IsVisibleFocusReferenceViewer)
		SLATE_EVENT(FOnClicked, OnClickedDiff)
		SLATE_EVENT(FOnClicked, OnClickedFocusViewport)
		SLATE_EVENT(FOnClicked, OnClickedFocusContentBrowser)
		SLATE_EVENT(FOnClicked, OnClickedFocusReferenceViewer)
		SLATE_EVENT(FOnCheckStateChanged, OnCheckStateChanged)

	SLATE_END_ARGS()

public:
	/** Construct this widget */
	void Construct(const FArguments& InArgs);

	/** See the IsChecked attribute */
	void SetIsChecked(bool bInIsChecked);

	/** Color */
	FSlateColor GetUsernameForegroundColor() const;

	/* Icon */
	const FSlateBrush* GetLoadedStateIcon() const;

	/* Text */
	FText GetLoadedStateText() const;

private:
	/** Are we checked? */
	TAttribute<bool> IsChecked;

	/** Are we loaded? */
	TAttribute<bool> IsLoaded;

	/** The instantiated thumbnail */
	TSharedPtr<FSlateDynamicImageBrush> Thumbnail;

	/** Styles */
	FButtonStyle FocusButtonStyle;

	/** Buttons */
	TSharedPtr<SButton> DiffButton;
	TSharedPtr<SButton> FocusButtonViewport;
	TSharedPtr<SButton> FocusButtonContentBrowser;
	TSharedPtr<SButton> FocusButtonReferenceViewer;
};
