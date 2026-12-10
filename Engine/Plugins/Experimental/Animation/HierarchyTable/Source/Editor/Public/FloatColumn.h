// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IHierarchyTableColumn.h"
#include "Misc/Optional.h"

#define LOCTEXT_NAMESPACE "HierarchyTableColumn_Float"

struct FHierarchyTableColumn_Float : public IHierarchyTableColumn
{
public:
	FHierarchyTableColumn_Float() = default;

	// InMinValue and InMaxValue limit the values that can be entered.
	// Either can be left unset for no limit.
	FHierarchyTableColumn_Float(TOptional<float> InMinValue, TOptional<float> InMaxValue);

	virtual FName GetColumnId() const override { return FName("Float"); }
	virtual FText GetColumnLabel() const override { return LOCTEXT("FloatLabel", "Float"); }
	virtual float GetColumnSize() const override { return 1.0f; }

	HIERARCHYTABLEEDITOR_API virtual TSharedRef<SWidget> CreateEntryWidget(TObjectPtr<UHierarchyTable> HierarchyTable, int32 EntryIndex) override;
	HIERARCHYTABLEEDITOR_API virtual TSharedRef<SWidget> CreateHeaderWidget() override;

private:
	TOptional<float> MinValue;
	TOptional<float> MaxValue;
};

inline FHierarchyTableColumn_Float::FHierarchyTableColumn_Float(TOptional<float> InMinValue, TOptional<float> InMaxValue)
	: MinValue(InMinValue)
	, MaxValue(InMaxValue)
{
}

#undef LOCTEXT_NAMESPACE
