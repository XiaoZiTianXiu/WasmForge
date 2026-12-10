// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChooserEditorSettings.h"
#include "Misc/CoreDelegates.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChooserEditorSettings)

UChooserEditorSettings::UChooserEditorSettings()
{
	FCoreDelegates::OnPreExit.AddLambda([]()
	{
		Get().SaveConfig();
	});
}

#if WITH_EDITOR

FText UChooserEditorSettings::GetSectionText() const
{
	return NSLOCTEXT("Chooser", "ChooserEditorSettingsName", "Chooser Editor");
}

FText UChooserEditorSettings::GetSectionDescription() const
{
	return NSLOCTEXT("Chooser", "ChooserEditorSettingsDesc", "Configure options for the Chooser Plugin.");
}

#endif

FName UChooserEditorSettings::GetCategoryName() const
{
	return FName(TEXT("Plugins"));
}

UChooserEditorSettings& UChooserEditorSettings::Get()
{
	UChooserEditorSettings* MutableCDO = GetMutableDefault<UChooserEditorSettings>();
	check(MutableCDO != nullptr)
	
	return *MutableCDO;
}

