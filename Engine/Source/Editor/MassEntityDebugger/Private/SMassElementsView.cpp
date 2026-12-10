// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SMassElementsView.h"

#include "Framework/Views/TableViewMetadata.h"
#include "MassArchetypeData.h"
#include "MassDebuggerModel.h"
#include "MassEntityManager.h"
#include "MassProcessor.h"
#include "Misc/TextFilter.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "SMassDebugger"

//----------------------------------------------------------------------//
// SElementsView
//----------------------------------------------------------------------//
namespace UE::MassDebugger::ElementsView
{
	namespace Private
	{
		static const FLazyName ColumnName = TEXT("Name");
		static const FLazyName ColumnNumArchetypes = TEXT("Archetypes");
		static const FLazyName ColumnNumEntities = TEXT("Entities");

		static FText GetElementTypeDisplayName(UE::Mass::EElementType Type)
		{
			switch (Type)
			{
			case UE::Mass::EElementType::Fragment: return LOCTEXT("ElementType_Fragment", "Fragments");
			case UE::Mass::EElementType::Tag: return LOCTEXT("ElementType_Tag", "Tags");
			case UE::Mass::EElementType::ChunkFragment: return LOCTEXT("ElementType_ChunkFragment", "Chunk Fragments");
			case UE::Mass::EElementType::SharedFragment: return LOCTEXT("ElementType_SharedFragment", "Shared Fragments");
			case UE::Mass::EElementType::ConstSharedFragment: return LOCTEXT("ElementType_ConstSharedFragment", "Const Shared Fragments");
			default: return LOCTEXT("ElementType_Unknown", "Unknown");
			}
		}
	}

void SElementsView::Construct(const FArguments& InArgs, TSharedRef<FMassDebuggerModel> InDebuggerModel)
{ 
#if WITH_MASSENTITY_DEBUG
	Initialize(InDebuggerModel);
	TSharedRef<SHeaderRow> HeaderRowWidget =
		SNew(SHeaderRow)
		+ SHeaderRow::Column(Private::ColumnName)
		.DefaultLabel(LOCTEXT("ElementColumnName", "Element Type"))
		.FillWidth(0.5f)
		.SortMode(this, &SElementsView::GetColumnSortMode, Private::ColumnName.Resolve())
		.OnSort(this, &SElementsView::OnColumnSortModeChanged)
		+ SHeaderRow::Column(Private::ColumnNumArchetypes)
		.DefaultLabel(LOCTEXT("ElementColumnArchetypes", "Archetypes"))
		.FillWidth(0.25f)
		.SortMode(this, &SElementsView::GetColumnSortMode, Private::ColumnNumArchetypes.Resolve())
		.OnSort(this, &SElementsView::OnColumnSortModeChanged)
		+ SHeaderRow::Column(Private::ColumnNumEntities)
		.DefaultLabel(LOCTEXT("ElementColumnEntities", "Entities"))
		.FillWidth(0.25f)
		.SortMode(this, &SElementsView::GetColumnSortMode, Private::ColumnNumEntities.Resolve())
		.OnSort(this, &SElementsView::OnColumnSortModeChanged);

	SAssignNew(ElementsList, SListView<FElementsTableRowPtr>)
		.ListItemsSource(&ItemsSource)
		.OnGenerateRow(this, &SElementsView::OnGenerateElementRow)
		.HeaderRow(HeaderRowWidget);

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f, 2.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SComboButton)
				.ToolTipText(LOCTEXT("FilterMenuTooltip", "Filter visible element categories and toggle display of unused elements."))
				.OnGetMenuContent(this, &SElementsView::BuildFilterMenuContent)
				.ButtonContent()
				[
					SNew(STextBlock).Text(LOCTEXT("FilterMenuLabel", "Filter"))
				]
			]
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		[
			ElementsList.ToSharedRef()
		]
	];

	RefreshElementList();

#else // WITH_MASSENTITY_DEBUG
	ChildSlot
	[
		SNew(STextBlock)
		.Text(LOCTEXT("MassEntityDebuggingNotEnabled", "Mass Entity Debugging Not Enabled for this configuration"))
		.Justification(ETextJustify::Center)
	];
#endif // WITH_MASSENTITY_DEBUG
}

TSharedRef<ITableRow> SElementsView::OnGenerateElementRow(FElementsTableRowPtr InItem, const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(SElementsTableRow, OwnerTable, InItem);
}

EColumnSortMode::Type SElementsView::GetColumnSortMode(FName ColumnId) const
{
	if (SortByColumnId != ColumnId)
	{
		return EColumnSortMode::None;
	}

	return bSortAscending ? EColumnSortMode::Ascending : EColumnSortMode::Descending;
}

void SElementsView::OnColumnSortModeChanged(const EColumnSortPriority::Type SortPriority, const FName& ColumnId, const EColumnSortMode::Type InSortMode)
{
	if (SortPriority == EColumnSortPriority::Primary)
	{
		SortByColumnId = ColumnId;
		bSortAscending = InSortMode == EColumnSortMode::Ascending ? true : false;
	}
	RefreshElementList();
}

bool SElementsView::IsTypeFilterEnabled(UE::Mass::EElementType ElementType) const
{
	if (ElementType == UE::Mass::EElementType::MAX)
	{
		return false;
	}
	return (EnabledTypeMask & (1u << static_cast<uint8>(ElementType))) != 0;
}

ECheckBoxState SElementsView::GetTypeFilterCheckState(UE::Mass::EElementType ElementType) const
{
	return IsTypeFilterEnabled(ElementType) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SElementsView::OnTypeFilterCheckStateChanged(ECheckBoxState NewState, UE::Mass::EElementType ElementType)
{
	if (ElementType == UE::Mass::EElementType::MAX)
	{
		return;
	}
	const uint8 Bit = 1u << static_cast<uint8>(ElementType);
	const uint8 NewMask = (NewState == ECheckBoxState::Checked) ? (EnabledTypeMask | Bit) : (EnabledTypeMask & ~Bit);
	if (NewMask != EnabledTypeMask)
	{
		EnabledTypeMask = NewMask;
		RefreshElementList();
	}
}

ECheckBoxState SElementsView::GetShowUnusedCheckState() const
{
	return bShowUnusedElements ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SElementsView::OnShowUnusedCheckStateChanged(ECheckBoxState NewState)
{
	const bool bNewValue = (NewState == ECheckBoxState::Checked);
	if (bShowUnusedElements != bNewValue)
	{
		bShowUnusedElements = bNewValue;
		RefreshElementList();
	}
}

TSharedRef<SWidget> SElementsView::BuildFilterMenuContent()
{
	TSharedRef<SVerticalBox> MenuBox = SNew(SVerticalBox);

	for (uint8 TypeIndex = 0; TypeIndex < static_cast<uint8>(UE::Mass::EElementType::MAX); ++TypeIndex)
	{
		const UE::Mass::EElementType ElementType = static_cast<UE::Mass::EElementType>(TypeIndex);
		// Chunk fragments are an implementation detail; always include them in the list without exposing a toggle.
		if (ElementType == UE::Mass::EElementType::ChunkFragment)
		{
			continue;
		}
		MenuBox->AddSlot()
		.AutoHeight()
		.Padding(8.f, 2.f)
		[
			SNew(SCheckBox)
			.IsChecked(this, &SElementsView::GetTypeFilterCheckState, ElementType)
			.OnCheckStateChanged(this, &SElementsView::OnTypeFilterCheckStateChanged, ElementType)
			[
				SNew(STextBlock).Text(Private::GetElementTypeDisplayName(ElementType))
			]
		];
	}

	MenuBox->AddSlot()
	.AutoHeight()
	.Padding(4.f, 2.f)
	[
		SNew(SSeparator)
	];

	MenuBox->AddSlot()
	.AutoHeight()
	.Padding(8.f, 2.f)
	[
		SNew(SCheckBox)
		.IsChecked(this, &SElementsView::GetShowUnusedCheckState)
		.OnCheckStateChanged(this, &SElementsView::OnShowUnusedCheckStateChanged)
		.ToolTipText(LOCTEXT("ShowUnusedElementsTooltip", "When checked, also list element types not present in any archetype."))
		[
			SNew(STextBlock).Text(LOCTEXT("ShowUnusedElements", "Show Unused"))
		]
	];

	return MenuBox;
}

void SElementsView::OnRefresh()
{
#if WITH_MASSENTITY_DEBUG
	RefreshElementList();
#endif // WITH_MASSENTITY_DEBUG
}

void SElementsView::RefreshElementList()
{
	ItemsSource.Reset();
#if WITH_MASSENTITY_DEBUG
	if (!DebuggerModel.IsValid())
	{
		return;
	}

	ItemsSource.Reserve(DebuggerModel->CachedElementData.Num());

	for (TSharedPtr<FMassDebuggerElementData>& ElementData : DebuggerModel->CachedElementData)
	{
		const UScriptStruct* StructType = ElementData->Type.Get();
		if (!StructType)
		{
			continue;
		}
		if (!IsTypeFilterEnabled(UE::Mass::FElementBitSet::DetermineElementType(StructType)))
		{
			continue;
		}
		if (!bShowUnusedElements && ElementData->Archetypes.Num() == 0)
		{
			continue;
		}
		ItemsSource.Add(ElementData);
	}

	if (SortByColumnId == Private::ColumnName)
	{
		auto SortName = [bAscending = bSortAscending](const TSharedPtr<FMassDebuggerElementData>& A, const TSharedPtr<FMassDebuggerElementData>& B)
		{
			const int32 Compare = A->Name.CompareTo(B->Name);
			return bAscending ? Compare < 0 : Compare > 0;
		};
		ItemsSource.StableSort(SortName);
	}
	else if (SortByColumnId == Private::ColumnNumArchetypes)
	{
		auto SortArchetypes = [bAscending = bSortAscending](const TSharedPtr<FMassDebuggerElementData>& A, const TSharedPtr<FMassDebuggerElementData>& B)
		{
			return bAscending ? A->Archetypes.Num() < B->Archetypes.Num() : A->Archetypes.Num() > B->Archetypes.Num();
		};
		ItemsSource.StableSort(SortArchetypes);
	}
	else if (SortByColumnId == Private::ColumnNumEntities)
	{
		auto SortEntities = [bAscending = bSortAscending](const TSharedPtr<FMassDebuggerElementData>& A, const TSharedPtr<FMassDebuggerElementData>& B)
		{
			return bAscending ? A->NumEntities < B->NumEntities : A->NumEntities > B->NumEntities;
		};
		ItemsSource.StableSort(SortEntities);
	}

	if (ElementsList.IsValid())
	{
		ElementsList->RequestListRefresh();
	}
#endif // WITH_MASSENTITY_DEBUG
}

//----------------------------------------------------------------------//
// SElementsTableRow - Represents a single row in the list
//----------------------------------------------------------------------//
void SElementsTableRow::Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTableView, FElementsTableRowPtr InElementDataPtr)
{
#if WITH_MASSENTITY_DEBUG

	ElementDataPtr = InElementDataPtr;

	SMultiColumnTableRow<FElementsTableRowPtr>::Construct(
		SMultiColumnTableRow<FElementsTableRowPtr>::FArguments()
		.ShowSelection(false)
		, InOwnerTableView);

#endif //WITH_MASSENTITY_DEBUG
}

TSharedRef<SWidget> SElementsTableRow::GenerateWidgetForColumn(const FName& InColumnName)
{
	TSharedRef<SWidget> CellWidget = SNullWidget::NullWidget;

#if WITH_MASSENTITY_DEBUG

	if (!ElementDataPtr.IsValid())
	{
		return CellWidget;
	}

	if (InColumnName == Private::ColumnName)
	{
		SAssignNew(CellWidget, STextBlock)
			.Text(ElementDataPtr->Name)
			.ToolTipText(ElementDataPtr->Type.IsValid() ? FText::FromString(ElementDataPtr->Type.Pin()->GetPathName()) : LOCTEXT("InvalidElementPath", "Invalid Element Struct"));
	}
	else if (InColumnName == Private::ColumnNumArchetypes)
	{
		SAssignNew(CellWidget, STextBlock)
			.Text(FText::AsNumber(ElementDataPtr->Archetypes.Num()))
			.Justification(ETextJustify::Right);
	}
	else if (InColumnName == Private::ColumnNumEntities)
	{
		SAssignNew(CellWidget, STextBlock)
			.Text(FText::AsNumber(ElementDataPtr->NumEntities))
			.Justification(ETextJustify::Right);
	}

#endif //WITH_MASSENTITY_DEBUG

	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
			.Padding(FMargin(4.f, 0.f))
			.VAlign(VAlign_Center)
			[
				CellWidget
			];
}

} // UE::MassDebugger::ElementsView

#undef LOCTEXT_NAMESPACE