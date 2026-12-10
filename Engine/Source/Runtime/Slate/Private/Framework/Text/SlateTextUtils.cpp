// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Framework/Text/SlateTextUtils.h"
#include "Styling/SlateTypes.h"

bool SlateTextUtils::IsEllipsisPolicy(const ETextOverflowPolicy& InOverflowPolicy)
{
	return	InOverflowPolicy == ETextOverflowPolicy::Ellipsis ||
			InOverflowPolicy == ETextOverflowPolicy::MultilineEllipsis ||
			InOverflowPolicy == ETextOverflowPolicy::MiddleEllipsis;
}
