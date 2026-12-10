// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "USDProjectSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(USDProjectSettings)

#if WITH_EDITOR
void UUsdProjectSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	UDeveloperSettings::PostEditChangeProperty(PropertyChangedEvent);

	// Allows settings to be applied even if the properties were set via utility blueprints/Python
	SaveConfig();
}
#endif	  // WITH_EDITOR
