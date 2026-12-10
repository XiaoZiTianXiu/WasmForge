// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TypedElementMementoizedColumns.h"

#include "Elements/Columns/TypedElementVisibilityColumns.h"


UTedsVisibilityColumnMementoTranslator::UTedsVisibilityColumnMementoTranslator()
{
	// To sync any visibility changes via re-instance back to the world we add the FVisibilityChangedTag to the row
	ColumnToAddOnRestore = FVisibilityChangedTag::StaticStruct();
}

const UScriptStruct* UTedsVisibilityColumnMementoTranslator::GetColumnType() const
{
	return FVisibleInEditorColumn::StaticStruct();
}
