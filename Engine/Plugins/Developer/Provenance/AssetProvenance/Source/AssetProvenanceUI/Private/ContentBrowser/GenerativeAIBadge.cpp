// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ContentBrowser/GenerativeAIBadge.h"

#include "AssetRegistry/AssetData.h"
#include "ContentBrowserDelegates.h"
#include "ContentBrowserModule.h"
#include "HAL/IConsoleManager.h"
#include "Internationalization/Internationalization.h"
#include "Layout/Visibility.h"
#include "Modules/ModuleManager.h"
#include "Provenance/Utils/GenerativeAIAssetUtils.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "GenerativeAIBadge"

namespace UE::AssetProvenanceUI::GenerativeAIBadgeDetail
{
constexpr const TCHAR* ContentBrowserModuleName = TEXT("ContentBrowser");

static TAutoConsoleVariable<bool> CVarShowGenerativeAIBadge(
	TEXT("AssetProvenance.ShowGenerativeAIBadge"),
	false,
	TEXT("Whether the content browser marks assets whose provenance records a generative AI model doing some of the work.")
	);

/** Polled by each badge rather than read once, so changing the variable shows or hides the badges already on screen. */
static EVisibility GetBadgeVisibility()
{
	return CVarShowGenerativeAIBadge.GetValueOnGameThread() ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

static TSharedRef<SWidget> MakeBadge(const FAssetData& InAssetData)
{
	if (!AssetProvenance::GenerativeAIAssetUtils::RecordsGenerativeAI(InAssetData))
	{
		return SNullWidget::NullWidget;
	}

	// Purple rather than the primary blue, which is also what a selected tile is filled with.
	return SNew(SBorder)
		.Visibility_Static(&GetBadgeVisibility)
		.BorderImage(FAppStyle::GetBrush("ContentBrowser.AssetTagBackground"))
		.BorderBackgroundColor(FStyleColors::AccentPurple)
		.Padding(FMargin(3.0f, 0.0f))
		[
			SNew(STextBlock)
			.Text(LOCTEXT("BadgeText", "AI"))
			.Font(FAppStyle::GetFontStyle("SmallFontBold"))
			.ColorAndOpacity(FStyleColors::White)
		];
}

static TSharedRef<SWidget> MakeToolTip(const FAssetData& InAssetData)
{
	if (!AssetProvenance::GenerativeAIAssetUtils::RecordsGenerativeAI(InAssetData))
	{
		return SNullWidget::NullWidget;
	}

	return SNew(STextBlock)
		.Visibility_Static(&GetBadgeVisibility)
		.Text(LOCTEXT("BadgeToolTip", "Made with generative AI: this asset's provenance says a generative AI model created or changed it, or something it was made from."));
}
}

namespace UE::AssetProvenanceUI
{
FGenerativeAIBadge::FGenerativeAIBadge()
{
	FContentBrowserModule& ContentBrowser = FModuleManager::LoadModuleChecked<FContentBrowserModule>(GenerativeAIBadgeDetail::ContentBrowserModuleName);
	ExtraStateGeneratorHandle = ContentBrowser.AddAssetViewExtraStateGenerator(FAssetViewExtraStateGenerator(
		FOnGenerateAssetViewExtraStateIndicators::CreateStatic(&GenerativeAIBadgeDetail::MakeBadge),
		FOnGenerateAssetViewExtraStateIndicators::CreateStatic(&GenerativeAIBadgeDetail::MakeToolTip)
		));
}

FGenerativeAIBadge::~FGenerativeAIBadge()
{
	FContentBrowserModule* const ContentBrowser = FModuleManager::GetModulePtr<FContentBrowserModule>(GenerativeAIBadgeDetail::ContentBrowserModuleName);
	if (ContentBrowser)
	{
		ContentBrowser->RemoveAssetViewExtraStateGenerator(ExtraStateGeneratorHandle);
	}
}
}

#undef LOCTEXT_NAMESPACE
