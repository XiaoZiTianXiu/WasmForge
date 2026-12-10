// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/AssetLabelWidget.h"

#include "Elements/Framework/TypedElementAttributeBinding.h"
#include "TedsAssetDataColumns.h"
#include "TedsAssetDataHelper.h"
#include "TedsAssetDataWidgetColumns.h"
#include "TedsTableViewerWidgetColumns.h"
#include "Widgets/SToolTip.h"
#include "Widgets/Text/STextBlock.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetLabelWidget)

#define LOCTEXT_NAMESPACE "FAssetLabelWidgetConstructor"

void UAssetLabelWidgetFactory::RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
	UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage::Queries;
	DataStorageUi.RegisterWidgetFactory<FAssetLabelWidgetConstructor>(
		DataStorageUi.FindPurpose(IUiProvider::FPurposeInfo("ContentBrowser", "RowLabel", NAME_None).GeneratePurposeID()),
		TColumn<FAssetNameColumn>());
}

FAssetLabelWidgetConstructor::FAssetLabelWidgetConstructor()
	: FSimpleWidgetConstructor(StaticStruct())
{
}

FAssetLabelWidgetConstructor::FAssetLabelWidgetConstructor(const UScriptStruct* TypeInfo)
	: FSimpleWidgetConstructor(TypeInfo)
{
}

TSharedPtr<SWidget> FAssetLabelWidgetConstructor::CreateWidget(UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow, UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	using namespace UE::Editor::DataStorage;

	FAttributeBinder Binder(TargetRow, DataStorage);

	TAttribute<FText> AssetName = Binder.BindData(
		&FAssetNameColumn::Name,
		[](const FName& InName) -> FText
		{
			return FText::FromString(TedsAssetDataHelper::RemoveSlashFromStart(InName.ToString()));
		});

	TSharedRef<STextBlock> TextBlock = SNew(STextBlock)
				.Text(AssetName)
				.OverflowPolicy(ETextOverflowPolicy::MiddleEllipsis);

	if (!DataStorage->HasColumns<FTedsTableViewerHasTooltipTag>(WidgetRow))
	{
		TextBlock->SetToolTipText(Binder.BindTextFormat(
							LOCTEXT("AssetLabelTooltip",
								"{Name}\n\nVirtual path: {VirtualPath}\n  Asset path: {AssetPath}\n  Verse path: {VersePath}"))
							.Arg(TEXT("Name"), &FAssetNameColumn::Name)
							.Arg(TEXT("VirtualPath"), &FVirtualPathColumn_Experimental::VirtualPath, LOCTEXT("PathNotSet", "<not set>"))
							.Arg(TEXT("AssetPath"), &FAssetPathColumn_Experimental::Path, LOCTEXT("PathNotSet", "<not set>"))
							.Arg(TEXT("VersePath"), &FVersePathColumn::VersePath,
								[](const UE::Core::FVersePath& Path)
								{
									return FText::FromStringView(Path.AsStringView());
								},
								LOCTEXT("PathNotSet", "<not set>")));
	}

	return TextBlock;
}

#undef LOCTEXT_NAMESPACE
