// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TedsAssetDataStyle.h"

#include "AssetThumbnail.h"
#include "Fonts/SlateFontInfo.h"
#include "Layout/Margin.h"
#include "Styling/AppStyle.h"
#include "Styling/ISlateStyle.h"
#include "Styling/SlateColor.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/StyleColors.h"

namespace UE::TedsAssetData
{
	TSharedPtr<FTedsAssetDataStyle> FTedsAssetDataStyle::Instance = nullptr;

	FName FTedsAssetDataStyle::GetTedsAssetDataStyleSetName()
	{
		static const FName StyleSetName("TedsAssetData");
		return StyleSetName;
	}

	const FSlateColor& FTedsAssetDataStyle::GetDefaultLabelColor()
	{
		static const FSlateColor Color(FStyleColors::Foreground); 
		return Color;
	}
	const FSlateColor& FTedsAssetDataStyle::GetDefaultValueColor()
	{
		static const FSlateColor Color(FStyleColors::White); 
		return Color;
	}
	const FMargin& FTedsAssetDataStyle::GetDefaultLabelPadding()
	{
		static const FMargin Padding(0.f, 0.f, 4.f, 6.f); 
		return Padding;
	}
	const FMargin& FTedsAssetDataStyle::GetDefaultValuePadding()
	{
		static const FMargin Padding(0.f); 
		return Padding;
	}
	float FTedsAssetDataStyle::GetDefaultIconSize()
	{
		return 16.f;
	}

	FTedsAssetDataStyle::FTedsAssetDataStyle()
		: FSlateStyleSet(GetTedsAssetDataStyleSetName())
	{
		const ISlateStyle& AppStyle = FAppStyle::Get();

		const FSlateFontInfo CellFont = AppStyle.GetFontStyle("ContentBrowser.AssetTileViewNameFont");
		const FSlateFontInfo TooltipFont = AppStyle.GetFontStyle("ContentBrowser.Tooltip.EntryFont");

		const FSlateColor& LabelColor = GetDefaultLabelColor();
		const FSlateColor& ValueColor = GetDefaultValueColor();
		const FMargin& LabelPadding = GetDefaultLabelPadding();
		const FMargin& ValuePadding = GetDefaultValuePadding();
		const float IconSize = GetDefaultIconSize();

		const FName CellPrefixName = "Cell";

		Set(ISlateStyle::Join(CellPrefixName, ".AssetFont"), CellFont);
		Set(ISlateStyle::Join(CellPrefixName, ".LabelColor"), LabelColor);
		Set(ISlateStyle::Join(CellPrefixName, ".ValueColor"), ValueColor);
		Set(ISlateStyle::Join(CellPrefixName, ".LabelPadding"), LabelPadding);
		Set(ISlateStyle::Join(CellPrefixName, ".ValuePadding"), ValuePadding);
		Set(ISlateStyle::Join(CellPrefixName, ".IconSize"), IconSize);

		const FName TooltipPrefixName = "Tooltip";

		Set(ISlateStyle::Join(TooltipPrefixName, ".AssetFont"), TooltipFont);
		Set(ISlateStyle::Join(TooltipPrefixName, ".LabelColor"), LabelColor);
		Set(ISlateStyle::Join(TooltipPrefixName, ".ValueColor"), ValueColor);
		Set(ISlateStyle::Join(TooltipPrefixName, ".LabelPadding"), LabelPadding);
		Set(ISlateStyle::Join(TooltipPrefixName, ".ValuePadding"), ValuePadding);
		Set(ISlateStyle::Join(TooltipPrefixName, ".IconSize"), IconSize);
	}

	void FTedsAssetDataStyle::Register()
	{
		if (!Instance.IsValid())
		{
			Instance = MakeShareable(new FTedsAssetDataStyle());
			FSlateStyleRegistry::RegisterSlateStyle(*Instance);
		}
	}

	void FTedsAssetDataStyle::Unregister()
	{
		if (Instance.IsValid())
		{
			FSlateStyleRegistry::UnRegisterSlateStyle(*Instance);
			Instance.Reset();
		}
	}
}
