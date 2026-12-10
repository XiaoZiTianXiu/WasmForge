// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NDIMediaSettings.h"

#include "NDIMediaAPI.h"

UNDIMediaSettings::UNDIMediaSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName  = TEXT("NDI Media");
}

const TCHAR* UNDIMediaSettings::GetNDILibRedistUrl() const
{
	return TEXT(NDILIB_REDIST_URL);
}