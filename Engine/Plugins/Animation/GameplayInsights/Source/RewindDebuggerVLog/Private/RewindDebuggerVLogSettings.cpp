// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RewindDebuggerVLogSettings.h"
#include "Misc/CoreDelegates.h"
#include "VisualLogger/VisualLoggerUserSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RewindDebuggerVLogSettings)

URewindDebuggerVLogSettings::URewindDebuggerVLogSettings()
{
	FCoreDelegates::OnPreExit.AddLambda([]()
	{
		Get()->SaveConfig();
	});
}

#if WITH_EDITOR

FText URewindDebuggerVLogSettings::GetSectionText() const
{
	return NSLOCTEXT("RewindDebuggerVLogSettings", "RewindDebuggerVLogSettingsName", "Rewind Debugger (Visual Log)");
}

FText URewindDebuggerVLogSettings::GetSectionDescription() const
{
	return NSLOCTEXT("RewindDebuggerVLogSettings", "RewindDebuggerVLogSettingsDescription", "Configure options for the visual log tracks in the Rewind Debugger.");
}

#endif // WITH_EDITOR

FName URewindDebuggerVLogSettings::GetCategoryName() const
{
	return FName(TEXT("Plugins"));
}

void URewindDebuggerVLogSettings::PostInitProperties()
{
	Super::PostInitProperties();

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	if (DisplayVerbosity != 0)
	{
		for (const FName& Category : DisplayCategories)
		{
			if (!DisplayCategoryVerbosities.Contains(Category))
			{
				DisplayCategoryVerbosities.Add(Category, DisplayVerbosity);
			}
		}
		DisplayVerbosity = 0;
		SaveConfig();
	}

	// Migration to UVisualLoggerUserSettings::DisplayCategoryStates.
	// Combines membership in DisplayCategories (the "should render" gate) and per-category verbosity from DisplayCategoryVerbosities into a single struct per category.
	// The label gate (bRenderLabel) has no legacy source - so freshly-migrated rows leave it at the struct default (false).
	// Migration does not overwrite entries already present in the new location so it is idempotent across reloads.
	const bool bHasLegacyDisplayState = !DisplayCategories.IsEmpty()
		|| !DisplayCategoryVerbosities.IsEmpty();

	if (bHasLegacyDisplayState)
	{
		UVisualLoggerUserSettings* VisLogSettings = GetMutableDefault<UVisualLoggerUserSettings>();

		TSet<FName> AllCategoryNames;
		AllCategoryNames.Reserve(DisplayCategories.Num() + DisplayCategoryVerbosities.Num());
		AllCategoryNames.Append(DisplayCategories);
		for (const TPair<FName, uint8>& Pair : DisplayCategoryVerbosities)
		{
			AllCategoryNames.Add(Pair.Key);
		}

		// InCategoryName here (not CategoryName) to avoid shadowing UDeveloperSettings::CategoryName.
		for (const FName& InCategoryName : AllCategoryNames)
		{
			if (VisLogSettings->DisplayCategoryStates.Contains(InCategoryName))
			{
				continue;
			}

			FVisualLoggerCategoryDisplayState NewState;
			NewState.bShouldRender = DisplayCategories.Contains(InCategoryName);
			if (const uint8* StoredVerbosity = DisplayCategoryVerbosities.Find(InCategoryName))
			{
				NewState.RenderingMaxVerbosity = *StoredVerbosity;
			}
			VisLogSettings->DisplayCategoryStates.Add(InCategoryName, NewState);
		}

		VisLogSettings->SaveConfig();
		VisLogSettings->ApplySettings();

		DisplayCategories.Reset();
		DisplayCategoryVerbosities.Reset();
		SaveConfig();
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

TNotNull<URewindDebuggerVLogSettings*> URewindDebuggerVLogSettings::Get()
{
	return GetMutableDefault<URewindDebuggerVLogSettings>();
}
