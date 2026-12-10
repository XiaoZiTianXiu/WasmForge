// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Internationalization/Cultures/LeetCulture.h"

#if ENABLE_LOC_TESTING

FLeetCulture::FLeetCulture(const FCultureRef& InInvariantCulture)
	: InvariantCulture(InInvariantCulture)
{
}

const FString& FLeetCulture::StaticGetName()
{
	static const FString LeetCultureName = "LEET";
	return LeetCultureName;
}

#endif
