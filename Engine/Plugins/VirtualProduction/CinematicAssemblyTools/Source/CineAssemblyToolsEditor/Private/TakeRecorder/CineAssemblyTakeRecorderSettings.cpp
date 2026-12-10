// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CineAssemblyTakeRecorderSettings.h"

#include "CineAssembly.h"
#include "TakePresetSettings.h"

void UCineAssemblyTakeRecorderSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	UObject::PostEditChangeProperty(PropertyChangedEvent);
	SaveConfig();

	const FName PropertyName = PropertyChangedEvent.GetPropertyName();
	if (PropertyName == GET_MEMBER_NAME_CHECKED(UCineAssemblyTakeRecorderSettings, AssemblySchema))
	{
		OnAssemblySchemaChangedDelegate.Broadcast();
	}
}

bool UCineAssemblyTakeRecorderSettings::CanEditAssemblySchema() const
{
	return UTakePresetSettings::Get()->GetTargetRecordClass() == UCineAssembly::StaticClass();
}
