// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SRowToolTip.h"

#include "DataStorage/Features.h"
#include "Elements/Columns/TypedElementTypeInfoColumns.h"
#include "Elements/Framework/TypedElementMetaData.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "Styling/AppStyle.h"
#include "Widgets/SNullWidget.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SRowToolTip)

#define LOCTEXT_NAMESPACE "SRowToolTip"

namespace UE::Editor::DataStorage
{
	void SRowToolTip::Construct(const FArguments& InArgs)
	{
		DataRowHandle = InArgs._DataRowHandle;

		if (AreEditorDataStorageFeaturesEnabled())
		{
			DataStorage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
			DataStorageUi = GetMutableDataStorageFeature<IUiProvider>(UiFeatureName);
		}

		SToolTip::Construct(
			SToolTip::FArguments()
			.TextMargin(FMargin(12.f, 8.f))
			.BorderImage(FAppStyle::GetBrush("AssetThumbnail.Tooltip.Border"))
			.Content()
			[
				SNullWidget::NullWidget
			]);
	}

	SRowToolTip::~SRowToolTip()
	{
		ReleaseWidgetRows();
	}

	bool SRowToolTip::IsEmpty() const
	{
		if (!DataStorage || !DataStorageUi || !DataStorage->IsRowAssigned(DataRowHandle))
		{
			return true;
		}

		return !DataStorage->IsRowAvailable(DataStorageUi->FindPurpose(RowToolTipPurposeID));
	}

	void SRowToolTip::OnOpening()
	{
		BuildContent();
	}

	void SRowToolTip::ReleaseWidgetRows()
	{
		if (CreatedWidgetRows.IsEmpty())
		{
			return;
		}

		if (DataStorage && AreEditorDataStorageFeaturesEnabled())
		{
			for (const RowHandle Row : CreatedWidgetRows)
			{
				if (DataStorage->IsRowAvailable(Row))
				{
					DataStorage->RemoveRow(Row);
				}
			}
		}
		CreatedWidgetRows.Reset();
	}

	void SRowToolTip::BuildContent()
	{
		ReleaseWidgetRows();

		if (!DataStorage || !DataStorageUi || !DataStorage->IsRowAssigned(DataRowHandle))
		{
			return;
		}

		const RowHandle PurposeRow = DataStorageUi->FindPurpose(RowToolTipPurposeID);
		if (!DataStorage->IsRowAvailable(PurposeRow))
		{
			return;
		}

		static const FMetaData EmptyToolTipMetaData;
		FGenericMetaDataView GenericMeta(EmptyToolTipMetaData);

		RowHandle CapturedWidgetRow = InvalidRowHandle;
		auto ConfigureRow = [this, &CapturedWidgetRow](
			const FTypedElementWidgetConstructor& Constructor,
			RowHandle UiRow,
			TConstArrayView<TWeakObjectPtr<const UScriptStruct>> MatchedColumns)
		{
			CapturedWidgetRow = UiRow;
			if (MatchedColumns.Num() > 0 && Constructor.GetAdditionalColumnsList().Contains(FTypedElementScriptStructTypeInfoColumn::StaticStruct()))
			{
				DataStorage->AddColumn(UiRow, FTypedElementScriptStructTypeInfoColumn
					{
						.TypeInfo = MatchedColumns[0]
					});
			}
		};

		TSharedPtr<SWidget> Widget = DataStorageUi->ConstructWidget(PurposeRow, IUiProvider::EMatchApproach::LongestMatch,
			DataRowHandle, GenericMeta, ConfigureRow);
		if (!Widget.IsValid())
		{
			return;
		}

		if (DataStorage->IsRowAvailable(CapturedWidgetRow))
		{
			CreatedWidgetRows.Add(CapturedWidgetRow);
		}

		SetContentWidget(Widget.ToSharedRef());
	}
} // namespace UE::Editor::DataStorage

void URowToolTipWidgetFactory::RegisterWidgetPurposes(UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage;

	DataStorageUi.RegisterWidgetPurpose(
		IUiProvider::FPurposeInfo(
			SRowToolTip::PurposeNamespace, SRowToolTip::PurposeName, NAME_None,
			IUiProvider::EPurposeType::UniqueByNameAndColumn,
			LOCTEXT("RowToolTipPurpose_Description",
				"Widget shown inside a row-level tooltip for one or more columns.")));
}

#undef LOCTEXT_NAMESPACE // SRowToolTip
