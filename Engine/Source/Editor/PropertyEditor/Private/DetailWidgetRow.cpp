// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DetailWidgetRow.h"
#include "PropertyEditorHelpers.h"

const float FDetailWidgetRow::DefaultValueMinWidth = 125.0f;
const float FDetailWidgetRow::DefaultValueMaxWidth = 125.0f;

const FName FDetailWidgetRow::FCustomMenuData::GetEntryName() const
{
	if (!EntryName.IsNone())
	{
		return EntryName;
	}
	
	return FName(Name.ToString().Replace(TEXT(" "), TEXT("")));
}
