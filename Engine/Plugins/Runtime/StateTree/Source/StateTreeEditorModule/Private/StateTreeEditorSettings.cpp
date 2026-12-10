// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeEditorSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(StateTreeEditorSettings)

UStateTreeEditorSettings::UStateTreeEditorSettings(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

#if WITH_EDITOR

FText UStateTreeEditorSettings::GetSectionText() const
{
	return NSLOCTEXT("StateTreeEditor", "StateTreeEditorSettingsName", "StateTree Editor");
}

FText UStateTreeEditorSettings::GetSectionDescription() const
{
	return NSLOCTEXT("StateTreeEditor", "StateTreeEditorSettingsDescription", "Configure options for the StateTree Editor.");
}

#endif // WITH_EDITOR

FName UStateTreeEditorSettings::GetCategoryName() const
{
	return FName(TEXT("Plugins"));
}
