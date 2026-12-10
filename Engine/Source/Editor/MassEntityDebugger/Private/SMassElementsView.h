// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "MassElement.h"
#include "SMassDebuggerViewBase.h"
#include "Templates/SharedPointer.h"
#include "Widgets/Views/STableRow.h"

struct FMassDebuggerElementData;

namespace UE::MassDebugger::ElementsView
{

using FElementsTableRowPtr = TSharedPtr<FMassDebuggerElementData>;

class SElementsTableRow : public SMultiColumnTableRow<FElementsTableRowPtr>
{
public:

	SLATE_BEGIN_ARGS(SElementsTableRow) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTableView, FElementsTableRowPtr InElementDataPtr);
	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& InColumnName) override;

private:
	FElementsTableRowPtr ElementDataPtr;
};


class SElementsView : public SMassDebuggerViewBase
{
public:
	SLATE_BEGIN_ARGS(SElementsView)
	{}
	SLATE_END_ARGS()
	void Construct(const FArguments& InArgs, TSharedRef<FMassDebuggerModel> InDebuggerModel);

	virtual void OnRefresh() override;
	virtual void OnProcessorsSelected(TConstArrayView<TSharedPtr<FMassDebuggerProcessorData>> SelectedProcessors, ESelectInfo::Type SelectInfo) override
	{}
	virtual void OnArchetypesSelected(TConstArrayView<TSharedPtr<FMassDebuggerArchetypeData>> SelectedArchetypes, ESelectInfo::Type SelectInfo) override
	{}

protected:
	TSharedRef<ITableRow> OnGenerateElementRow(FElementsTableRowPtr InItem, const TSharedRef<STableViewBase>& OwnerTable);
	void RefreshElementList();

	EColumnSortMode::Type GetColumnSortMode(FName ColumnId) const;
	void OnColumnSortModeChanged(const EColumnSortPriority::Type SortPriority, const FName& ColumnId, const EColumnSortMode::Type InSortMode);

	TSharedRef<SWidget> BuildFilterMenuContent();

	ECheckBoxState GetTypeFilterCheckState(UE::Mass::EElementType ElementType) const;
	void OnTypeFilterCheckStateChanged(ECheckBoxState NewState, UE::Mass::EElementType ElementType);

	ECheckBoxState GetShowUnusedCheckState() const;
	void OnShowUnusedCheckStateChanged(ECheckBoxState NewState);

	bool IsTypeFilterEnabled(UE::Mass::EElementType ElementType) const;

private:
	TSharedPtr<SListView<FElementsTableRowPtr>> ElementsList;
	TArray<FElementsTableRowPtr> ItemsSource;
	FName SortByColumnId;
	bool bSortAscending = true;
	bool bShowUnusedElements = false;
	// Bit per UE::Mass::EElementType value; all enabled by default.
	static_assert(static_cast<uint8>(UE::Mass::EElementType::MAX) <= 8, "EnabledTypeMask storage (uint8) is too narrow; widen to uint16/uint32.");
	uint8 EnabledTypeMask = (1u << static_cast<uint8>(UE::Mass::EElementType::MAX)) - 1u;
};

} // UE::MassDebugger::ElementsView