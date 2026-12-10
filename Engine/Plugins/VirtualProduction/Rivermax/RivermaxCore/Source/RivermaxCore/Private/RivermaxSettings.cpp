// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RivermaxSettings.h"


FName URivermaxSettings::GetCategoryName() const
{
	return TEXT("Plugins");
}

#if WITH_EDITOR
FText URivermaxSettings::GetSectionText() const
{
	return NSLOCTEXT("RivermaxCorePlugin", "RivermaxSettingsSection", "NVIDIA Rivermax");
}
#endif //WITH_EDITOR
