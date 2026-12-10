// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Styling/SlateColor.h"
#include "UObject/PropertyTag.h"
#include "Styling/StyleColors.h"
#include "SlateGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SlateColor)

bool FSlateColor::SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot)
{
	if (Tag.GetType().IsStruct(NAME_Color))
	{
		FColor OldColor;
		Slot << OldColor;
		*this = FSlateColor(FLinearColor(OldColor));

		return true;
	}
	else if (Tag.GetType().IsStruct(NAME_LinearColor))
	{
		FLinearColor OldColor;
		Slot << OldColor;
		*this = FSlateColor(OldColor);

		return true;
	}

	return false;
}

const FLinearColor& FSlateColor::GetColorFromTable() const
{
	return USlateThemeManager::Get().GetColor(ColorTableId);
}

