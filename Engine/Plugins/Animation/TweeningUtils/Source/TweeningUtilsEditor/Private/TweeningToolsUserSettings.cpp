// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TweeningToolsUserSettings.h"

#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TweeningToolsUserSettings)

UTweeningToolsUserSettings* UTweeningToolsUserSettings::Get()
{
	return GetMutableDefault<UTweeningToolsUserSettings>();
}
