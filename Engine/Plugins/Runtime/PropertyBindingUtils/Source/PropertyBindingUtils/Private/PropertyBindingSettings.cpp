// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PropertyBindingSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PropertyBindingSettings)

UPropertyBindingSettings::UPropertyBindingSettings()
{
	//These metadata are needed to keep the display.
	//Additional metadata can be added to the ini file.
	MetaDataToKeepWhenPromotingToParameter.Add("Bitmask");
	MetaDataToKeepWhenPromotingToParameter.Add("BitmaskEnum");
}
