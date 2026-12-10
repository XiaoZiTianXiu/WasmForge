// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TedsAssetDataHelper.h"

#include "ContentBrowserModule.h"
#include "Fonts/SlateFontInfo.h"
#include "IContentBrowserSingleton.h"
#include "Internationalization/Text.h"
#include "Layout/Margin.h"
#include "Styling/AppStyle.h"
#include "Styling/ISlateStyle.h"
#include "Styling/SlateColor.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/StyleDefaults.h"
#include "Templates/UnrealTemplate.h"
#include "Types/SlateStructs.h"
#include "TedsAssetDataColumns.h"
#include "TedsAssetDataStyle.h"
#include "TedsAssetDataWidgetColumns.h"
#include "DataStorage/Features.h"
#include "Elements/Columns/TypedElementMiscColumns.h"
#include "Elements/Columns/WidgetPurposeColumns.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "TedsAssetDataHelpers"

namespace TedsAssetDataHelper
{
	namespace MetaDataNames
	{
		static const FLazyName ThumbnailStatus("bAllowAssetStatusThumbnailOverlay");
		static const FLazyName ThumbnailFadeIn("bAllowFadeIn");
		static const FLazyName ThumbnailHintText("bAllowHintText");
		static const FLazyName ThumbnailRealTimeOnHovered("bAllowRealTimeOnHovered");
		static const FLazyName ThumbnailSizeOffset("ThumbnailSizeOffset");
		static const FLazyName ThumbnailCanDisplayEditModePrimitiveTools("CanDisplayEditModePrimitiveTools");

		FName GetThumbnailStatusMetaDataName() { return ThumbnailStatus; }
		FName GetThumbnailFadeInMetaDataName() { return ThumbnailFadeIn; }
		FName GetThumbnailHintTextMetaDataName() { return ThumbnailHintText; }
		FName GetThumbnailRealTimeOnHoveredMetaDataName() { return ThumbnailRealTimeOnHovered; }
		FName GetThumbnailSizeOffsetMetaDataName() { return ThumbnailSizeOffset; }
		FName GetThumbnailCanDisplayEditModePrimitiveTools() { return ThumbnailCanDisplayEditModePrimitiveTools; }
	}

	namespace TableView
	{
		static FLazyName TableViewerWidgetTableName("Editor_TableViewerWidgetTable");

		FName GetWidgetTableName() { return TableViewerWidgetTableName; }
	}

	FString RemoveSlashFromStart(const FString& InStringToModify)
	{
		FString StringToReturn = InStringToModify;
		int32 StartingSlashToRemoveIndex = INDEX_NONE;

		for (int32 Index = 0; Index < StringToReturn.Len(); ++Index)
		{
			if (StringToReturn[Index] == TEXT('/'))
			{
				// Add 1 since we later use RightChop which use the count and not the index
				StartingSlashToRemoveIndex = Index + 1;
			}
			else
			{
				break;
			}
		}

		if (StartingSlashToRemoveIndex != INDEX_NONE)
		{
			StringToReturn = StringToReturn.RightChop(StartingSlashToRemoveIndex);
		}

		return StringToReturn;
	}

	FString RemoveAllFromLastSlash(const FString& InStringToModify)
	{
		int32 LastSlashToRemoveIndex = INDEX_NONE;
		InStringToModify.FindLastChar(TEXT('/'), LastSlashToRemoveIndex);

		if (LastSlashToRemoveIndex != INDEX_NONE)
		{
			return InStringToModify.Left(LastSlashToRemoveIndex);
		}

		return InStringToModify;
	}

	const FSlateBrush* GetFolderIconBrush(EFolderType FolderType)
	{
		switch (FolderType)
		{
			case EFolderType::Developer:
				return FAppStyle::GetBrush(FName(TEXT("ContentBrowser.AssetTreeFolderClosedDeveloper")));

			case EFolderType::PluginRoot:
				return FAppStyle::GetBrush(FName(TEXT("ContentBrowser.AssetTreeFolderClosedPluginRoot")));

			// TODO: Cpp and Virtual are not currently checked, see TedsAssetData PopulatePathDataTableRow for more info
			case EFolderType::Code:
				return FAppStyle::GetBrush(FName(TEXT("ContentBrowser.AssetTreeFolderClosedCode")));

			case EFolderType::CustomVirtual:
				return FAppStyle::GetBrush(FName(TEXT("ContentBrowser.AssetTreeFolderClosedVirtual")));

			case EFolderType::Normal:
			default:
				return FAppStyle::GetBrush(FName(TEXT("ContentBrowser.ColumnViewFolderIcon")));
		}
	}

}

namespace UE::TedsAssetData::Private
{
	const ISlateStyle* GetStyleSet()
	{
		return FSlateStyleRegistry::FindSlateStyle(FTedsAssetDataStyle::GetTedsAssetDataStyleSetName());
	}

	FSlateFontInfo StyleFont(FName StyleName)
	{
		if (const ISlateStyle* Style = GetStyleSet())
		{
			return Style->GetFontStyle(ISlateStyle::Join(StyleName, ".AssetFont"));
		}
		return FStyleDefaults::GetFontInfo(10);
	}

	FSlateColor StyleColor(FName StyleName, const ANSICHAR* Key, const FSlateColor& Default)
	{
		const ISlateStyle* Style = GetStyleSet();
		return Style ? Style->GetSlateColor(ISlateStyle::Join(StyleName, Key), nullptr, Default) : Default;
	}

	FMargin StyleMargin(FName StyleName, const ANSICHAR* Key, const FMargin& Default)
	{
		const ISlateStyle* Style = GetStyleSet();
		return Style ? Style->GetMargin(ISlateStyle::Join(StyleName, Key), nullptr, Default) : Default;
	}

	float StyleFloat(FName StyleName, const ANSICHAR* Key, float Default)
	{
		const ISlateStyle* Style = GetStyleSet();
		return Style ? Style->GetFloat(ISlateStyle::Join(StyleName, Key), nullptr, Default) : Default;
	}

	// Structural row builders
	TSharedRef<SWidget> MakeValueRowImpl(
		const TAttribute<FText>& Value,
		const TAttribute<FSlateFontInfo>& Font,
		const TAttribute<FSlateColor>& ValueColor,
		const TAttribute<FMargin>& ValuePadding)
	{
		return SNew(SBox)
			.Padding(ValuePadding)
			[
				SNew(STextBlock)
				.Font(Font)
				.ColorAndOpacity(ValueColor)
				.Text(Value)
				.ToolTipText(Value)
			];
	}

	TSharedRef<SWidget> MakeIconValueRowImpl(
		const FSlateBrush* Icon,
		const FSlateColor& IconColor,
		const TAttribute<FText>& Value,
		const TAttribute<FSlateFontInfo>& Font,
		const TAttribute<FSlateColor>& TextColor,
		const TAttribute<FOptionalSize>& IconExtent)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(SBox)
				.WidthOverride(IconExtent)
				.HeightOverride(IconExtent)
				[
					SNew(SImage)
					.Image(Icon)
					.ColorAndOpacity(IconColor)
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Font(Font)
				.ColorAndOpacity(TextColor)
				.Text(Value)
			];
	}

	TSharedRef<SWidget> MakeIconOverlayValueRowImpl(
		const FSlateBrush* Icon,
		const FSlateBrush* Overlay,
		const FSlateColor& IconColor,
		const TAttribute<FText>& Value,
		const TAttribute<FSlateFontInfo>& Font,
		const TAttribute<FSlateColor>& TextColor,
		const TAttribute<FOptionalSize>& IconExtent)
	{
		const TSharedRef<SOverlay> IconStack = SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SImage)
				.Image(Icon)
				.ColorAndOpacity(IconColor)
			];

		if (Overlay)
		{
			IconStack->AddSlot()
			[
				SNew(SImage)
				.Image(Overlay)
			];
		}

		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(SBox)
				.WidthOverride(IconExtent)
				.HeightOverride(IconExtent)
				[
					IconStack
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Font(Font)
				.ColorAndOpacity(TextColor)
				.Text(Value)
			];
	}

	TSharedRef<SWidget> MakeLabelValueRowImpl(
		const FText& Label,
		const TAttribute<FText>& Value,
		EOrientation Orientation,
		const TAttribute<FSlateFontInfo>& Font,
		const TAttribute<FSlateColor>& LabelColor,
		const TAttribute<FSlateColor>& ValueColor,
		const TAttribute<FMargin>& LabelPadding,
		const TAttribute<FMargin>& ValuePadding)
	{
		const TSharedRef<STextBlock> LabelBlock = SNew(STextBlock)
			.Font(Font)
			.ColorAndOpacity(LabelColor)
			.Text(FText::Format(LOCTEXT("AssetCellLabelFormat", "{0}:"), Label));

		const TSharedRef<STextBlock> ValueBlock = SNew(STextBlock)
			.Font(Font)
			.ColorAndOpacity(ValueColor)
			.Text(Value);

		if (Orientation == Orient_Vertical)
		{
			const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
			Box->AddSlot()
			.AutoHeight()
			.Padding(LabelPadding)[ 
				LabelBlock
			];
			Box->AddSlot()
			.AutoHeight()
			.Padding(ValuePadding)[ 
				ValueBlock
			];
			return Box;
		}

		const TSharedRef<SHorizontalBox> Box = SNew(SHorizontalBox);
		Box->AddSlot()
		.AutoWidth()
		.Padding(LabelPadding)
		[
			LabelBlock
		];
		Box->AddSlot()
		.AutoWidth()
		.Padding(ValuePadding)[ 
			ValueBlock
		];
		return Box;
	}

	// Label+value
	TSharedRef<SWidget> MakeLabelValueRow(const FText& Label, const TAttribute<FText>& Value, FName StyleName, EOrientation Orientation)
	{
		return MakeLabelValueRowImpl(Label, Value, Orientation,
			StyleFont(StyleName),
			StyleColor(StyleName, ".LabelColor", FTedsAssetDataStyle::GetDefaultLabelColor()),
			StyleColor(StyleName, ".ValueColor", FTedsAssetDataStyle::GetDefaultValueColor()),
			StyleMargin(StyleName, ".LabelPadding", FTedsAssetDataStyle::GetDefaultLabelPadding()),
			StyleMargin(StyleName, ".ValuePadding", FTedsAssetDataStyle::GetDefaultValuePadding()));
	}
}

namespace UE::TedsAssetData
{
	namespace AssetWidgetFactoryHelper
	{
		UE::Editor::DataStorage::RowHandle FindTooltipPurpose(UE::Editor::DataStorage::IUiProvider& DataStorageUi)
		{
			using namespace UE::Editor::DataStorage;
			return DataStorageUi.FindPurpose(IUiProvider::FPurposeInfo("General", "Cell", "Tooltip").GeneratePurposeID());
		}
	}
}

namespace TedsAssetDataHelper
{
	using namespace UE::TedsAssetData::Private;
	using UE::TedsAssetData::FTedsAssetDataStyle;

	TSharedRef<SWidget> MakeHorizontalLabelValueRow(const FText& Label, const TAttribute<FText>& Value, FName StyleName)
	{
		return MakeLabelValueRow(Label, Value, StyleName, Orient_Horizontal);
	}

	TSharedRef<SWidget> MakeVerticalLabelValueRow(const FText& Label, const TAttribute<FText>& Value, FName StyleName)
	{
		return MakeLabelValueRow(Label, Value, StyleName, Orient_Vertical);
	}

	TSharedRef<SWidget> MakeValueRow(const TAttribute<FText>& Value, FName StyleName)
	{
		return MakeValueRowImpl(Value,
			StyleFont(StyleName),
			StyleColor(StyleName, ".ValueColor", FTedsAssetDataStyle::GetDefaultValueColor()),
			StyleMargin(StyleName, ".ValuePadding", FTedsAssetDataStyle::GetDefaultValuePadding()));
	}

	TSharedRef<SWidget> MakeIconValueRow(const FSlateBrush* Icon, const FSlateColor& IconColor, const TAttribute<FText>& Value, FName StyleName)
	{
		return MakeIconValueRowImpl(Icon, IconColor, Value,
			StyleFont(StyleName),
			StyleColor(StyleName, ".LabelColor", FTedsAssetDataStyle::GetDefaultValueColor()),
			FOptionalSize(StyleFloat(StyleName, ".IconSize", FTedsAssetDataStyle::GetDefaultIconSize())));
	}

	TSharedRef<SWidget> MakeIconOverlayValueRow(const FSlateBrush* Icon, const FSlateBrush* Overlay, const FSlateColor& IconColor, const TAttribute<FText>& Value, FName StyleName)
	{
		return MakeIconOverlayValueRowImpl(Icon, Overlay, IconColor, Value,
			StyleFont(StyleName),
			StyleColor(StyleName, ".LabelColor", FTedsAssetDataStyle::GetDefaultValueColor()),
			FOptionalSize(StyleFloat(StyleName, ".IconSize", FTedsAssetDataStyle::GetDefaultIconSize())));
	}
}

#undef LOCTEXT_NAMESPACE


