// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MarkingMenuTypes.h"

#include "Misc/CString.h"

namespace UE::MarkingMenus::Private
{
	constexpr const TCHAR* SlotNames[] =
	{
		TEXT("N"),
		TEXT("NE"),
		TEXT("E"),
		TEXT("SE"),
		TEXT("S"),
		TEXT("SW"),
		TEXT("W"),
		TEXT("NW"),
		TEXT("Overflow"),
	};
}

const TCHAR* LexToString(EMarkingMenuSlot InSlot)
{
	const int32 Index = static_cast<int32>(InSlot);
	if (Index < 0 || Index >= UE_ARRAY_COUNT(UE::MarkingMenus::Private::SlotNames))
	{
		return TEXT("Invalid");
	}
	return UE::MarkingMenus::Private::SlotNames[Index];
}

bool LexTryParseString(EMarkingMenuSlot& OutSlot, const TCHAR* InText)
{
	if (InText == nullptr)
	{
		return false;
	}

	for (int32 Index = 0; Index < UE_ARRAY_COUNT(UE::MarkingMenus::Private::SlotNames); ++Index)
	{
		if (FCString::Strcmp(InText, UE::MarkingMenus::Private::SlotNames[Index]) == 0)
		{
			OutSlot = static_cast<EMarkingMenuSlot>(Index);
			return true;
		}
	}
	return false;
}
