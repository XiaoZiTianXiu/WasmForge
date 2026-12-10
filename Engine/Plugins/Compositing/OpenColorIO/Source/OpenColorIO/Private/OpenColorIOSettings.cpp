// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenColorIOSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(OpenColorIOSettings)

UOpenColorIOSettings::UOpenColorIOSettings()
	: bUseLegacyProcessor(false)
	, bUse32fLUT(false)
	, bSupportInverseViewTransforms(false)
{

}

FName UOpenColorIOSettings::GetCategoryName() const
{
	return TEXT("Plugins");
}

#if WITH_EDITOR
FText UOpenColorIOSettings::GetSectionText() const
{
	return NSLOCTEXT("OpenColorIOSettings", "OpenColorIOSettingsSection", "OpenColorIO");
}

FName UOpenColorIOSettings::GetSectionName() const
{
	return TEXT("OpenColorIO");
}
#endif
