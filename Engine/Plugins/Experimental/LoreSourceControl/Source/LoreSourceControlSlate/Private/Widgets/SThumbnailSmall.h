// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/** Forward declarations */
struct FSlateDynamicImageBrush;

/** Widget for displaying a small thumbnail */
class SThumbnailSmall : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SThumbnailSmall) : _IsDeleted(false), _IsChecked(false) {}
		SLATE_ARGUMENT(FString, AssetClass)
		SLATE_ARGUMENT(FSlateColor, AssetColor)
		SLATE_ARGUMENT(FString, ThumbnailPath)
		SLATE_ARGUMENT(bool, IsDeleted)
		SLATE_ATTRIBUTE(bool, IsChecked)
	SLATE_END_ARGS()

public:
	/** Construct this widget */
	void Construct(const FArguments& InArgs);

	/** See the IsChecked attribute */
	void SetIsChecked(bool bInIsChecked);

private:
	/** Are we checked */
	TAttribute<bool> IsChecked;

	/** The instantiated thumbnail */
	TSharedPtr<FSlateDynamicImageBrush> Thumbnail;

	/** The instantiated thumbnail for the tooltip */
	TSharedPtr<FSlateDynamicImageBrush> ThumbnailToolTip;
};