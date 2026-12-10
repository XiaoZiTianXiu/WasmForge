// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Internationalization/Cultures/KeysCulture.h"

#if ENABLE_LOC_TESTING

FKeysCulture::FKeysCulture(const FCultureRef& InInvariantCulture)
	: InvariantCulture(InInvariantCulture)
{
}

const FString& FKeysCulture::StaticGetName()
{
	static const FString KeysCultureName = "keys";
	return KeysCultureName;
}

#endif
