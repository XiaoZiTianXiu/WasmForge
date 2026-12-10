// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MarkingMenusLevelEditorSettings.h"

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "Internationalization/Text.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Tools/Modes.h"

#define LOCTEXT_NAMESPACE "MarkingMenusLevelEditorSettings"

UMarkingMenusLevelEditorSettings::UMarkingMenusLevelEditorSettings()
{
	// Animation mode. The mode is named as data so that this module has no Control Rig dependency.
	EnabledInEditorModes = { FName(TEXT("EditMode.ControlRig")) };
}

bool UMarkingMenusLevelEditorSettings::AreTriggersEnabled(const FEditorModeTools& InModeTools) const
{
	if (bEnableInAllModes)
	{
		return true;
	}

	for (const FName Mode : EnabledInEditorModes)
	{
		if (InModeTools.IsModeActive(Mode))
		{
			return true;
		}
	}
	return false;
}

FText UMarkingMenusLevelEditorSettings::GetAvailabilityDescription() const
{
	if (bEnableInAllModes)
	{
		return LOCTEXT("AvailableInAllModes", "Level viewports, in every editor mode");
	}

	if (EnabledInEditorModes.IsEmpty())
	{
		return LOCTEXT("AvailableInNoMode", "Level viewports, in no editor mode");
	}

	// FEditorModeInfo's constructors are exported from EditorFramework, which this module does not link, so the registered
	// modes are copied out of the subsystem rather than looked up into a local FEditorModeInfo.
	const UAssetEditorSubsystem* AssetEditorSubsystem = (GEditor != nullptr) ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	const TArray<FEditorModeInfo> RegisteredModes = (AssetEditorSubsystem != nullptr) ? AssetEditorSubsystem->GetEditorModeInfoOrderedByPriority() : TArray<FEditorModeInfo>();

	TArray<FString> ModeNames;
	ModeNames.Reserve(EnabledInEditorModes.Num());
	for (const FName Mode : EnabledInEditorModes)
	{
		const FEditorModeInfo* ModeInfo = RegisteredModes.FindByPredicate([Mode](const FEditorModeInfo& InModeInfo)
		{
			return InModeInfo.ID == Mode;
		});
		if (ModeInfo != nullptr && !ModeInfo->Name.IsEmpty())
		{
			ModeNames.Add(ModeInfo->Name.ToString());
		}
		else
		{
			ModeNames.Add(Mode.ToString());
		}
	}

	if (ModeNames.Num() == 1)
	{
		return FText::Format(LOCTEXT("AvailableInOneMode", "Level viewports, in {0} mode"), FText::FromString(ModeNames[0]));
	}
	return FText::Format(LOCTEXT("AvailableInSeveralModes", "Level viewports, in any of these modes: {0}"), FText::FromString(FString::Join(ModeNames, TEXT(", "))));
}

FName UMarkingMenusLevelEditorSettings::GetContainerName() const
{
	return FName("Editor");
}

FName UMarkingMenusLevelEditorSettings::GetCategoryName() const
{
	return FName("Plugins");
}

#undef LOCTEXT_NAMESPACE
