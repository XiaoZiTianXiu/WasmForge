// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/FolderTooltipWidget.h"

#include "Elements/Columns/TypedElementFolderColumns.h"
#include "Elements/Columns/TypedElementSlateWidgetColumns.h"
#include "Elements/Framework/TypedElementAttributeBinding.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "Interfaces/IPluginManager.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"
#include "TedsAssetDataColumns.h"
#include "TedsAssetDataHelper.h"
#include "UObject/NameTypes.h"
#include "UObject/UnrealNames.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SRowToolTip.h"
#include "Widgets/Text/STextBlock.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(FolderTooltipWidget)

#define LOCTEXT_NAMESPACE "FolderTooltipWidget"

namespace UE::Editor::DataStorage::FolderTooltipPrivate
{
	bool IsTopLevelFolder(const FStringView InFolderPath)
	{
		int32 SlashCount = 0;
		for (const TCHAR PathChar : InFolderPath)
		{
			if (PathChar == TEXT('/'))
			{
				if (++SlashCount > 1)
				{
					break;
				}
			}
		}

		return SlashCount == 1;
	}

	void AddToToolTipInfoBox(const TSharedRef<SVerticalBox>& InfoBox, const FText& Key, const FText& Value)
	{
		InfoBox->AddSlot()
			.Padding(0.f, 0.f, 0.f, 6.f)
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(0, 0, 4, 0)
				[
					SNew(STextBlock)
					.Font(FAppStyle::GetFontStyle("ContentBrowser.Tooltip.EntryFont"))
					.Text(FText::Format(NSLOCTEXT("AssetThumbnailToolTip", "AssetViewTooltipFormat", "{0}:"), Key))
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(STextBlock)
					.Font(FAppStyle::GetFontStyle("ContentBrowser.Tooltip.EntryFont"))
					.ColorAndOpacity(FStyleColors::White)
					.Text(Value)
				]
			];
	}

	const FSlateBrush* GetFolderImage(EFolderType InFolderType)
	{
		switch (InFolderType)
		{
			case EFolderType::Developer:
				return FAppStyle::GetBrush(FName(TEXT("ContentBrowser.ListViewDeveloperFolderIcon")));

			case EFolderType::PluginRoot:
				return FAppStyle::GetBrush(FName(TEXT("ContentBrowser.ListViewPluginFolderIcon")));

			case EFolderType::Code:
				return FAppStyle::GetBrush(FName(TEXT("ContentBrowser.ListViewCodeFolderIcon")));

			case EFolderType::CustomVirtual:
				return FAppStyle::GetBrush(FName(TEXT("ContentBrowser.ListViewVirtualFolderIcon")));

			case EFolderType::Normal:
			default:
				return FAppStyle::GetBrush(FName(TEXT("ContentBrowser.ListViewFolderIcon")));
		}
	}
} // namespace UE::Editor::DataStorage::FolderTooltipPrivate

void UFolderTooltipWidgetFactory::RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
	UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	DataStorageUi.RegisterWidgetFactory<FFolderTooltipWidgetConstructor>(
		DataStorageUi.FindPurpose(SRowToolTip::RowToolTipPurposeID),
		TColumn<FFolderTag>() && TColumn<FAssetPathColumn_Experimental>());
}

FFolderTooltipWidgetConstructor::FFolderTooltipWidgetConstructor()
	: FSimpleWidgetConstructor(StaticStruct())
{
}

TSharedPtr<SWidget> FFolderTooltipWidgetConstructor::CreateWidget(
	UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow,
	UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::FolderTooltipPrivate;

	FAttributeBinder Binder(TargetRow, DataStorage);

	TSharedRef<SVerticalBox> InfoBox = SNew(SVerticalBox);

	if (const FAssetPathColumn_Experimental* AssetPathColumn = DataStorage->GetColumn<FAssetPathColumn_Experimental>(TargetRow))
	{
		const FText FolderPath = FText::FromName(AssetPathColumn->Path);
		AddToToolTipInfoBox(InfoBox, LOCTEXT("TileViewTooltipPath", "Path"), FolderPath);

		const FName InternalPath = AssetPathColumn->Path;
		if (!InternalPath.IsNone())
		{
			FNameBuilder FolderPathBuilder(InternalPath);
			if (IsTopLevelFolder(FStringView(FolderPathBuilder)))
			{
				FStringView PluginName(FolderPathBuilder);
				PluginName.RightChopInline(1);

				if (TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(PluginName))
				{
					if (Plugin->GetDescriptor().Description.Len() > 0)
					{
						AddToToolTipInfoBox(InfoBox, LOCTEXT("TileViewTooltipPluginDescription", "Plugin Description"),
							FText::FromString(Plugin->GetDescriptor().Description));
					}
				}
			}
		}
	}

	TAttribute<const FSlateBrush*> FolderImage = Binder.BindData(&FFolderTypeColumn_Experimental::FolderType,
		[] (EFolderType InFolderType) { return GetFolderImage(InFolderType); });

	return SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.f, 0.f, 0.f, 6.f)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(Binder.BindData(&FAssetNameColumn::Name, [] (FName InName)
					{
						return FText::FromString(TedsAssetDataHelper::RemoveSlashFromStart(InName.ToString()));
					}))
					.ColorAndOpacity(FStyleColors::White)
					.Font(FAppStyle::GetFontStyle("ContentBrowser.Tooltip.EntryFont"))
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.f, 0.f, 4.f, 0.f)
				[
					SNew(SBox)
					.WidthOverride(16.f)
					.HeightOverride(16.f)
					[
						SNew(SImage)
						.ColorAndOpacity(Binder.BindData(&FSlateColorColumn::Color))
						.Image(FolderImage)
					]
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Font(FAppStyle::GetFontStyle("ContentBrowser.Tooltip.EntryFont"))
					.Text(LOCTEXT("FolderNameBracketedLabel", "Folder"))
				]
			]
		]

		+ SVerticalBox::Slot()
		.Padding(FMargin(0.f, 6.f))
		.AutoHeight()
		[
			SNew(SSeparator)
			.Orientation(Orient_Horizontal)
			.Thickness(1.f)
			.ColorAndOpacity(COLOR("#484848FF"))
			.SeparatorImage(FAppStyle::Get().GetBrush("WhiteBrush"))
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			InfoBox
		];
}

#undef LOCTEXT_NAMESPACE
