// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"

class UHierarchyTable;

struct IHierarchyTableColumn
{
public:
	virtual FName GetColumnId() const = 0;
	virtual FText GetColumnLabel() const = 0;
	virtual float GetColumnSize() const = 0;

	virtual TSharedRef<SWidget> CreateEntryWidget(TObjectPtr<UHierarchyTable> HierarchyTable, int32 EntryIndex) = 0;

	virtual TSharedRef<SWidget> CreateHeaderWidget() = 0;
};
