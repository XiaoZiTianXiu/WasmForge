// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCharacterEditorWardrobeSettings.h"


FText UMetaHumanCharacterEditorWardrobeSettings::SlotNameToCategoryName(const FName& InSlotName, const FText& InTextFallback) const
{
	if (const FText* FoundText = SlotNameToCategoryNameMap.Find(InSlotName))
	{
		return *FoundText;
	}
	else
	{
		return InTextFallback;
	}
}
