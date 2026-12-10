// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CollectionSettings.h"
#include "Internationalization/Internationalization.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CollectionSettings)

#if WITH_EDITOR
FText UCollectionSettings::GetSectionText() const
{
 	return NSLOCTEXT("Collections", "CollectionsSettingsSection", "Collections");
}

FText UCollectionSettings::GetSectionDescription() const
{
	return NSLOCTEXT("Collections", "CollectionsSettingsDescription", "Settings affecting Asset Collections in Editor");
}
#endif
