// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/AssetTooltip/AssetTooltipWidget.h"

#include "Elements/Columns/TypedElementPackageColumns.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "Styling/AppStyle.h"
#include "TedsAssetDataColumns.h"
#include "Styling/StyleColors.h"
#include "UObject/NameTypes.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/SRowToolTip.h"


#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetTooltipWidget)

#define LOCTEXT_NAMESPACE "AssetTooltipWidget"

void UAssetTooltipWidgetFactory::RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
	UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	DataStorageUi.RegisterWidgetFactory<FAssetTooltipWidgetConstructor>(
		DataStorageUi.FindPurpose(SRowToolTip::RowToolTipPurposeID),
		TColumn<FAssetNameColumn>() && TColumn<FAssetClassColumn>());
}

FAssetTooltipWidgetConstructor::FAssetTooltipWidgetConstructor()
	: FSimpleWidgetConstructor(StaticStruct())
{
}

TSharedPtr<SWidget> FAssetTooltipWidgetConstructor::CreateWidget(
	UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow,
	UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	using namespace UE::Editor::DataStorage;

	const IUiProvider::FPurposeID CBCellPurposeID =
		IUiProvider::FPurposeInfo("General", "Cell", "Tooltip").GeneratePurposeID();
	const RowHandle CBCellPurposeRow = DataStorageUi->FindPurpose(CBCellPurposeID);

	TSharedPtr<SWidget> NameCellWidget;
	TSharedPtr<SWidget> ClassCellWidget;
	TArray<TSharedRef<SWidget>> BodyWidgets;

	auto IsNameColumn = [](const TWeakObjectPtr<const UScriptStruct>& Col)
	{
		return Col == FAssetNameColumn::StaticStruct();
	};

	auto IsClassColumn = [](const TWeakObjectPtr<const UScriptStruct>& Col)
	{
		return Col == FAssetClassColumn::StaticStruct();
	};

	TArray<TWeakObjectPtr<const UScriptStruct>> CapturedColumns;
	TWeakObjectPtr<const UScriptStruct> CapturedConstructorType;
	auto ConfigureRow = [&CapturedColumns, &CapturedConstructorType](
		const FTypedElementWidgetConstructor& Constructor,
		RowHandle /*WidgetRow*/,
		TConstArrayView<TWeakObjectPtr<const UScriptStruct>> MatchedColumns)
	{
		CapturedColumns.Reset(MatchedColumns.Num());
		CapturedColumns.Append(MatchedColumns.GetData(), MatchedColumns.Num());
		CapturedConstructorType = Constructor.GetTypeInfo();
	};

	auto OnWidgetCreated = [&](const TSharedRef<SWidget>& CellWidget, RowHandle /*WidgetRow*/)
	{
		if (CapturedColumns.ContainsByPredicate(IsNameColumn))
		{
			NameCellWidget = CellWidget;
		}
		else if (CapturedColumns.ContainsByPredicate(IsClassColumn))
		{
			ClassCellWidget = CellWidget;
		}
		else
		{
			BodyWidgets.Add(CellWidget);
		}
	};

	DataStorageUi->ConstructWidgets(CBCellPurposeRow, IUiProvider::EMatchApproach::LongestMatch,
		TargetRow, Arguments, ConfigureRow, OnWidgetCreated);

	const TSharedRef<SVerticalBox> HeaderRows = SNew(SVerticalBox);
	if (NameCellWidget.IsValid())
	{
		HeaderRows->AddSlot()
			.AutoHeight()
			.VAlign(VAlign_Center)
			.Padding(0.f)
			[
				NameCellWidget.ToSharedRef()
			];
	}
	if (ClassCellWidget.IsValid())
	{
		HeaderRows->AddSlot()
			.AutoHeight()
			.VAlign(VAlign_Center)
			[
				ClassCellWidget.ToSharedRef()
			];
	}

	const bool bHasHeader = NameCellWidget.IsValid() || ClassCellWidget.IsValid();
	const bool bHasBody = !BodyWidgets.IsEmpty();

	TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
	if (bHasHeader)
	{
		Content->AddSlot()
			.AutoHeight()
			.Padding(0.f, 0.f, 0.f, bHasBody ? 6.f : 0.f)
			[
				HeaderRows
			];
	}

	if (bHasBody)
	{
		Content->AddSlot()
			.Padding(FMargin(0.f, 6.f))
			.AutoHeight()
			[
				SNew(SSeparator)
				.Orientation(Orient_Horizontal)
				.Thickness(1.f)
				.ColorAndOpacity(COLOR("#484848FF"))
				.SeparatorImage(FAppStyle::Get().GetBrush("WhiteBrush"))
			];
	}
	
		
	for (int32 Index = 0; Index < BodyWidgets.Num(); ++Index)
	{
		Content->AddSlot()
			.AutoHeight()
			.Padding(0.f)
			[
				BodyWidgets[Index]
			];
	}

	return Content;
}

#undef LOCTEXT_NAMESPACE
