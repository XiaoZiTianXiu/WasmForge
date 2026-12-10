// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlModuleMenuBuilder.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Misc/Paths.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/StyleColors.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "LoreSourceControlModuleMenuBuilder"

namespace ModuleMenuBuilderUtil
{

/** Style name FMenuBuilder uses for its menu blocks, see FBaseMenuBuilder. */
static const FName MenuStyleName = "Menu";

/** Converts a boolean attribute into the visibility attribute it drives. */
static TAttribute<EVisibility> ToVisibility(const TAttribute<bool>& bInVisible)
{
	// Captured by value to keep the binding of the incoming attribute intact.
	return TAttribute<EVisibility>::CreateLambda(
		[bInVisible]()
		{
			return bInVisible.Get() ? EVisibility::Visible : EVisibility::Collapsed;
		});
}

/**
 * Builds the content of a menu entry, laid out like a regular AddMenuEntry() but with the status of the repository
 * in the place an entry reserves for its input binding.
 *
 * @param InIcon - Icon shown in front of the label. Collapsed when unset.
 * @param InLabel - Label of the entry. SMenuEntryBlock searches and highlights against its text block.
 * @param bInIsModified - Whether the repository holds changes that have not been checked in.
 * @param bInIsRewound - Whether the repository is rewound. Takes priority over the modified state.
 *
 * @return The menu entry content.
 */
static TSharedRef<SWidget> MakeMenuEntryContent(
	const FSlateIcon& InIcon,
	const TAttribute<FText>& InLabel,
	const TAttribute<bool>& bInIsModified,
	const TAttribute<bool>& bInIsRewound)
{
	// Mirror the metrics of SMenuEntryBlock::BuildMenuEntryWidget() so entries built here line up with regular ones.
	const ISlateStyle& MenuStyle = FCoreStyle::Get();
	const float MenuIconSize = MenuStyle.GetFloat(MenuStyleName, ".MenuIconSize", 16.0f);
	const FMargin SlotPadding(2.0f, 0.0f, 6.0f, 0.0f);

	// Drawn at full artwork size as the list row does, its clock face only covers the middle of the 26x26 canvas.
	const FSlateBrush* RewoundIconBrush = FRevisionControlStyleManager::Get().GetBrush("RevisionControl.Rewound");
	const FVector2f RewoundIconSize = RewoundIconBrush->GetImageSize();

	// Rewound pill, matching the cap SLoreSourceControlBranchHistoryListRow draws. Taller than the icon slot, so a
	// rewound entry sits a little taller than the other entries of the menu.
	const float RewoundPillHeight = 19.0f;
	const float RewoundPillWidth = RewoundIconSize.X;
	static const FSlateRoundedBoxBrush RewoundPillBrush(
		FStyleColors::Warning,
		FVector4(RewoundPillHeight * 0.5f, RewoundPillHeight * 0.5f, RewoundPillHeight * 0.5f, RewoundPillHeight * 0.5f),
		FVector2D(RewoundPillWidth, RewoundPillHeight));

	const FMargin RewoundIconPadding(0.0f, (RewoundPillHeight - RewoundIconSize.Y) * 0.5f); // Takes the overhang back out.

	const FSlateBrush* IconBrush = InIcon.GetIcon();
	const bool bHasIcon = InIcon.IsSet() && IconBrush->GetResourceName() != NAME_None;

	// The rewound badge takes priority, the two are never shown together.
	const TAttribute<bool> bShowModified = TAttribute<bool>::CreateLambda(
		[bInIsModified, bInIsRewound]()
		{
			return bInIsModified.Get() && !bInIsRewound.Get();
		});

	return SNew(SHorizontalBox)
		// Icon.
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(SlotPadding)
		[
			SNew(SBox)
			.Visibility(bHasIcon ? EVisibility::Visible : EVisibility::Collapsed)
			.WidthOverride(MenuIconSize + 2.0f)
			.HeightOverride(MenuIconSize)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.WidthOverride(MenuIconSize)
				.HeightOverride(MenuIconSize)
				[
					SNew(SImage)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Image(IconBrush)
				]
			]
		]
		// Label. Searching binds to this text block.
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.Padding(SlotPadding)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.TextStyle(&MenuStyle, ISlateStyle::Join(MenuStyleName, ".Label"))
			.Text(InLabel)
		]
		// Repository status, in the place of the input binding slot.
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(FMargin(8.0f, 0.0f, 2.0f, 0.0f))
		.VAlign(VAlign_Center)
		.HAlign(HAlign_Right)
		[
			// Fixed to the width of the widest status, so the dot and the badge share a centre from entry to entry.
			SNew(SBox)
			.WidthOverride(RewoundPillWidth)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(SOverlay)
				// Modified dot.
				+ SOverlay::Slot()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Visibility(ToVisibility(bShowModified))
					.Image(FAppStyle::Get().GetBrush("Icons.BulletPoint16"))
					.ColorAndOpacity(FStyleColors::AccentOrange)
					.DesiredSizeOverride(FVector2D(MenuIconSize, MenuIconSize))
					.ToolTipText(LOCTEXT("ModuleModified", "This repository has changes that have not been checked in."))
				]
				// Rewound badge.
				+ SOverlay::Slot()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(SOverlay)
					.Visibility(ToVisibility(bInIsRewound))
					.ToolTipText(LOCTEXT("ModuleRewound", "This repository is rewound to an earlier revision."))
					+ SOverlay::Slot()
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					[
						SNew(SImage)
						.Image(&RewoundPillBrush)
					]
					+ SOverlay::Slot()
					.Padding(RewoundIconPadding)
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					[
						SNew(SImage)
						.Image(RewoundIconBrush)
						.ColorAndOpacity(FStyleColors::AccentBlack)
					]
				]
			]
		];
}

} // namespace ModuleMenuBuilderUtil

void FLoreModuleMenuBuilder::AddModuleEntry(
	const FString& InRepositoryRoot,
	const FSlateIcon& InIcon,
	const FUIAction& InAction,
	const TAttribute<bool>& bInIsModified,
	const TAttribute<bool>& bInIsRewound)
{
	AddMenuEntry(
		InAction,
		ModuleMenuBuilderUtil::MakeMenuEntryContent(
			InIcon,
			FText::FromString(FPaths::GetCleanFilename(InRepositoryRoot)),
			bInIsModified,
			bInIsRewound),
		NAME_None,
		FText::FromString(InRepositoryRoot));
}

#undef LOCTEXT_NAMESPACE
