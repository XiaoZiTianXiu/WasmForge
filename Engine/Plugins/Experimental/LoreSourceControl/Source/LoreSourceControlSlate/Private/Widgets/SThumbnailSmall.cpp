// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SThumbnailSmall.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SToolTip.h"
#include "Styling/StyleColors.h"
#include "Misc/Paths.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/FileManager.h"

namespace SThumbnailSmallWidgetDefs
{
	const float ThumbnailSize = 50.f;
	const float ThumbnailSizeToolTip = 200.f;
}

/**
 * Construct this widget
 *
 * @param	InArgs	The declaration data for this widget
 */
void SThumbnailSmall::Construct(const SThumbnailSmall::FArguments& InArgs)
{
	IsChecked = InArgs._IsChecked;

	const FVector2D ThumbnailSize(SThumbnailSmallWidgetDefs::ThumbnailSize, SThumbnailSmallWidgetDefs::ThumbnailSize);
	const FVector2D ThumbnailSizeToolTip(SThumbnailSmallWidgetDefs::ThumbnailSizeToolTip, SThumbnailSmallWidgetDefs::ThumbnailSizeToolTip);

	const FString ThumbnailFile = InArgs._ThumbnailPath;

	bool bThumbnailExists = FPlatformFileManager::Get().GetPlatformFile().FileExists(*ThumbnailFile);
	if (bThumbnailExists)
	{
		Thumbnail = MakeShareable(new FSlateDynamicImageBrush(*ThumbnailFile, ThumbnailSize));
		ThumbnailToolTip = MakeShareable(new FSlateDynamicImageBrush(*ThumbnailFile, ThumbnailSizeToolTip));
	}

	// Thumbnail.
	const FSlateBrush* Image = nullptr;
	if (InArgs._IsDeleted)
	{
		Image = FAppStyle::Get().GetBrush("Icons.Delete");
	}
	else if (bThumbnailExists)
	{
		Image = Thumbnail.Get();
	}
	else
	{
	#if WITH_EDITOR
		Image = FAppStyle::Get().GetBrush("Icons.Info"); // TODO: Icon: Missing Thumbnail.
	#else
		Image = FAppStyle::Get().GetBrush("Icons.Info");
	#endif
	}

	// Thumbnail ToolTip.
	TSharedPtr<SToolTip> ToolTipWidget;
	if (InArgs._IsDeleted)
	{
		ToolTipWidget = SNew(SToolTip)
			.Text(NSLOCTEXT("SLoreSourceControlConflictResolution", "Deleted", "File has been deleted"));
	}
	else if (bThumbnailExists)
	{
		ToolTipWidget = SNew(SToolTip)
			.BorderImage(FCoreStyle::Get().GetBrush("ToolTip.Background"))
			.TextMargin(2.f)
			[
				SNew(SImage)
				.Visibility_Lambda([this]() { return ThumbnailToolTip.IsValid() ? EVisibility::Visible : EVisibility::Collapsed; })
				.Image(ThumbnailToolTip.Get())
			];
	}
	else
	{
		ToolTipWidget = SNew(SToolTip)
			.Text(NSLOCTEXT("SLoreSourceControlConflictResolution", "NoThumbnail", "Image not available"));
	}

	ChildSlot
	[
		SNew(SOverlay)
		+SOverlay::Slot()
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FStyleColors::Secondary)
			.Padding(2.f)
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FStyleColors::Panel)
				.Padding(0.f)
				[
					SNew(SBox)
					.WidthOverride(SThumbnailSmallWidgetDefs::ThumbnailSize)
					.HeightOverride(SThumbnailSmallWidgetDefs::ThumbnailSize)
					.VAlign(VAlign_Center)
					.HAlign(HAlign_Center)
					[
						SNew(SImage)
						.Image(Image)
						.ToolTip(ToolTipWidget)
					]
				]
			]
		]
		+ SOverlay::Slot()
		.VAlign(VAlign_Bottom)
		.HAlign(HAlign_Fill)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(InArgs._AssetColor)
			.Padding(FMargin(0, 2, 0, 0))
		]
	];
}

void SThumbnailSmall::SetIsChecked(bool bInIsChecked)
{
	IsChecked = bInIsChecked;
}