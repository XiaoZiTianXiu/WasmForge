// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SThumbnailLarge.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "SAvatar.h"
#include "Styling/StyleColors.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SToolTip.h"
#include "Misc/Paths.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/FileManager.h"

#define LOCTEXT_NAMESPACE "SLoreSourceControlConflictResolution"

/** Definitions */
namespace SThumbnailLargeWidgetDefs
{
	const float ThumbnailSize = 200.f;
}

/**
 * Construct this widget
 *
 * @param	InArgs	The declaration data for this widget
 */
void SThumbnailLarge::Construct(const SThumbnailLarge::FArguments& InArgs)
{
	IsLoaded = InArgs._IsLoaded;
	IsChecked = InArgs._IsChecked;

	const FVector2D ThumbnailSize(SThumbnailLargeWidgetDefs::ThumbnailSize, SThumbnailLargeWidgetDefs::ThumbnailSize);

	const FString ThumbnailFile = InArgs._ThumbnailPath;

	bool bThumbnailExists = FPlatformFileManager::Get().GetPlatformFile().FileExists(*ThumbnailFile);
	if (bThumbnailExists)
	{
		Thumbnail = MakeShareable(new FSlateDynamicImageBrush(*ThumbnailFile, ThumbnailSize));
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

	// Accompanying text.
	FText Text = FText::GetEmpty();
	if (InArgs._IsDeleted)
	{
		Text = NSLOCTEXT("SLoreSourceControlConflictResolution", "Deleted", "File has been deleted");
	}
	else if (!bThumbnailExists)
	{
		Text = NSLOCTEXT("SLoreSourceControlConflictResolution", "NoThumbnail", "Image not available");
	}

	// Styles.
	FocusButtonStyle = FAppStyle::Get().GetWidgetStyle<FButtonStyle>("SimpleButton");
	FocusButtonStyle.SetNormalPadding(FMargin(1.f, 1.f, 1.f, 1.f));
	FocusButtonStyle.SetPressedPadding(FMargin(1.f, 2.f, 1.f, 0.f));

	ChildSlot
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Top)
		[
			SNew(SCheckBox)
			.Style(FCoreStyle::Get(), "RadioButton")
			.OnCheckStateChanged(InArgs._OnCheckStateChanged)
			.IsChecked_Lambda([this]() { return IsChecked.Get() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		]
		+ SHorizontalBox::Slot()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SBorder)
					.Padding(Text.IsEmpty() ? 0.f : 1.f)
					.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FStyleColors::Secondary)
					[
						SNew(SBorder)
						.Padding(0.f)
						.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
						.BorderBackgroundColor(FStyleColors::Panel)
						[
							SNew(SBox)
							.HAlign(HAlign_Center)
							.VAlign(VAlign_Center)
							.WidthOverride(SThumbnailLargeWidgetDefs::ThumbnailSize)
							.HeightOverride(SThumbnailLargeWidgetDefs::ThumbnailSize)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.AutoWidth()
								[
									SNew(SImage)
									.Image(Image)
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								[
									SNew(SBox)
									.Padding(4.f, 0.f, 0.f, 0.f)
									.Visibility(Text.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
									[
										SNew(STextBlock)
										.Text(Text)
									]
								]
							]
						]
					]
				]
				+ SOverlay::Slot()
				.HAlign(HAlign_Fill)
				.VAlign(VAlign_Bottom)
				[
					SNew(SBorder)
					.Padding(0.f, 2.f, 0.f, 0.f)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(InArgs._AssetColor)
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Center)
			.Padding(0.f, 6.f, 0.f, 6.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(0.f, 0.f, 4.f, 0.f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SAvatar)
						.Identifier(InArgs._UserId)
						.Description(InArgs._UserName)
						.ToolTipText(FText::FromString(InArgs._UserName))
					]
				]
				+ SHorizontalBox::Slot()
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
						.Text(FText::FromString(InArgs._IsYou ? FString::Printf(TEXT("(%s) %s"), *LOCTEXT("You", "You").ToString(), *InArgs._UserName) : InArgs._UserName))
						.ToolTipText(FText::FromString(InArgs._UserId))
						.ColorAndOpacity(this, &SThumbnailLarge::GetUsernameForegroundColor)
					]
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 0.f, 4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::AsDateTime(InArgs._DateModified))
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 0.f, 4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SAssignNew(FocusButtonViewport, SButton)
					.ButtonStyle(&FocusButtonStyle)
					.ToolTipText(LOCTEXT("Button_FocusViewport_ToolTip", "Focus on this actor in the Level Viewport."))
					.OnClicked(InArgs._OnClickedFocusViewport)
					.IsEnabled(InArgs._IsEnabledFocusViewport)
					.IsFocusable(false)
					.Visibility_Lambda([IsVisible = InArgs._IsVisibleFocusViewport]() { return IsVisible.Get() ? EVisibility::Visible : EVisibility::Hidden; })
					.ContentPadding(0.f)
					[
						SNew(SImage)
					#if WITH_EDITOR
						.Image(FAppStyle::GetBrush("Icons.FrameActor"))
					#else
						.Image(FAppStyle::GetBrush("Icons.box-perspective"))
					#endif
						.ColorAndOpacity_Lambda([this]() { return FocusButtonViewport.IsValid() && FocusButtonViewport->IsHovered() ? EStyleColor::White : EStyleColor::Foreground; })
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.f, 0.f, 0.f, 0.f)
				[
					SAssignNew(FocusButtonContentBrowser, SButton)
					.ButtonStyle(&FocusButtonStyle)
					.ToolTipText(LOCTEXT("Button_FocusContentBrowser_ToolTip", "Find this asset in the Content Browser."))
					.OnClicked(InArgs._OnClickedFocusContentBrowser)
					.IsEnabled(InArgs._IsEnabledFocusContentBrowser)
					.IsFocusable(false)
					.Visibility_Lambda([IsVisible = InArgs._IsVisibleFocusContentBrowser]() { return IsVisible.Get() ? EVisibility::Visible : EVisibility::Hidden; })
					.ContentPadding(0.f)
					[
						SNew(SImage)
					#if WITH_EDITOR
						.Image(FAppStyle::GetBrush("Icons.BrowseContent"))
					#else
						.Image(FAppStyle::GetBrush("Icons.Search"))
					#endif
						.ColorAndOpacity_Lambda([this]() { return FocusButtonContentBrowser.IsValid() && FocusButtonContentBrowser->IsHovered() ? EStyleColor::White : EStyleColor::Foreground; })
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.f, 0.f, 0.f, 0.f)
				[
					SAssignNew(FocusButtonReferenceViewer, SButton)
					.ButtonStyle(&FocusButtonStyle)
					.ToolTipText(LOCTEXT("Button_FocusReferenceViewer_ToolTip", "See what other content uses or refers to this asset."))
					.OnClicked(InArgs._OnClickedFocusReferenceViewer)
					.IsEnabled(InArgs._IsEnabledFocusReferenceViewer)
					.IsFocusable(false)
					.Visibility_Lambda([IsVisible = InArgs._IsVisibleFocusReferenceViewer]() { return IsVisible.Get() ? EVisibility::Visible : EVisibility::Hidden; })
					.ContentPadding(0.f)
					[
						SNew(SImage)
						.Image(FAppStyle::GetBrush("Icons.Link"))
						.ColorAndOpacity_Lambda([this]() { return FocusButtonReferenceViewer.IsValid() && FocusButtonReferenceViewer->IsHovered() ? EStyleColor::White : EStyleColor::Foreground; })
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.f, 0.f, 0.f, 0.f)
				[
					SAssignNew(DiffButton, SButton)
					.ButtonStyle(&FocusButtonStyle)
					.ToolTipText(LOCTEXT("Button_Diff_ToolTip", "See changes between the conflicting versions of this asset."))
					.OnClicked(InArgs._OnClickedDiff)
					.IsEnabled(InArgs._IsEnabledDiff)
					.IsFocusable(false)
					.Visibility_Lambda([IsVisible = InArgs._IsVisibleDiff]() { return IsVisible.Get() ? EVisibility::Visible : EVisibility::Hidden; })
					.ContentPadding(0.f)
					[
						SNew(SImage)
						.Image(FAppStyle::GetBrush("SourceControl.Actions.Diff"))
						.ColorAndOpacity_Lambda([this]() { return DiffButton.IsValid() && DiffButton->IsHovered() ? EStyleColor::White : EStyleColor::Foreground; })
					]
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 0.f, 4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Image(this, &SThumbnailLarge::GetLoadedStateIcon)
					.ColorAndOpacity(FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText").ColorAndOpacity)
					.Visibility_Lambda([IsChecked = InArgs._IsChecked, IsLoaded = InArgs._IsLoaded]() { return IsChecked.Get() || IsLoaded.Get() ? EVisibility::Visible : EVisibility::Hidden; })
				]
				+ SHorizontalBox::Slot()
				.VAlign(VAlign_Center)
				.Padding(4.f, 0.f)
				[
					SNew(STextBlock)
					.Text(this, &SThumbnailLarge::GetLoadedStateText)
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
					.Visibility_Lambda([IsChecked = InArgs._IsChecked, IsLoaded = InArgs._IsLoaded]() { return IsChecked.Get() || IsLoaded.Get() ? EVisibility::Visible : EVisibility::Hidden; })
				]
			]
		]
	];
}

void SThumbnailLarge::SetIsChecked(bool bInIsChecked)
{
	IsChecked = bInIsChecked;
}

FSlateColor SThumbnailLarge::GetUsernameForegroundColor() const
{
	return IsChecked.Get() ? FSlateColor(FLinearColor::White) : FSlateColor::UseForeground();
}

const FSlateBrush* SThumbnailLarge::GetLoadedStateIcon() const
{
	return IsLoaded.Get()
		? FAppStyle::Get().GetBrush("Icons.Check")
		: FAppStyle::Get().GetBrush("Icons.Info");
}

FText SThumbnailLarge::GetLoadedStateText() const
{
	return IsLoaded.Get()
		? LOCTEXT("LoadedState_Yes", "Loaded in level")
		: LOCTEXT("LoadedState_No", "Reload level to preview");
}

#undef LOCTEXT_NAMESPACE