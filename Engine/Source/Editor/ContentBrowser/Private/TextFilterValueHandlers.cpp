// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TextFilterValueHandlers.h"

#include "TextFilterValueHandler.h"
#include "UObject/Class.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TextFilterValueHandlers)

class FTextFilterString;
struct FContentBrowserItem;

bool UTextFilterValueHandlers::HandleTextFilterValue(const FContentBrowserItem& InContentBrowserItem, const FTextFilterString& InValue, const ETextFilterTextComparisonMode InTextComparisonMode, bool& bOutIsMatch)
{

	return false;
}
