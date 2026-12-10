// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanStringUtils.h"

bool MetaHumanStringContainsWhitespace(const FString& InString)
{
	for (const FString::ElementType& Character : InString)
	{
		if (FChar::IsWhitespace(Character))
		{
			return true;
		}
	}
	return false;
}
