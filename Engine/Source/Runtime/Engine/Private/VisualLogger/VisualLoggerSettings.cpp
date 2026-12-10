// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VisualLogger/VisualLoggerSettings.h"

#if UE_DEBUG_RECORDING_ENABLED
#include "VisualLogger/VisualLogger.h"
#include "VisualLogger/VisualLoggerUserSettings.h"

void UVisualLoggerSettings::SetUseVerbosityFilterWhenRecording(const bool bEnable)
{
	// The bool acts as the recording-side primary verbosity-filter switch consumed by FVisualLogger::ResolveAndCheckFilter:
	//   false (default): recording bypasses the per-category RecordingMaxVerbosity cap and records every verbosity (legacy "record everything" semantics).
	//   true           : recording honors RecordingMaxVerbosity, which the filter registry seeds from FLogCategoryBase::GetVerbosity() at first touch
	//                    (see UE::VisualLogger::FCategoryFilterRegistry::ResolveOrRegisterFilter) so the initial cap matches the user's "Log <Cat> <Verb>" tuning at the time of first VLog.
	//                    Subsequent LogCategory verbosity changes do not propagate; use the vislog.filter.* console commands to retune the dedicated filter independently.
	//
	// Persistence: this setter is intentionally volatile.
	// The Editor Preferences UI persists changes through UDeveloperSettings' UpdateSinglePropertyInConfigFile machinery, so UI edits still survive editor restarts.
	// Console-command edits (vislog.[De]ActivateVerbosityFilterWhenRecording) are session-only by design.
	//
	// FVisualLogger::bUseVerbosityFilterWhenRendering is the symmetric switch for the immediate-render path, owned by UVisualLoggerUserSettings (per-user persistence)
	// since it represents an individual filter preference rather than a project-wide policy.

	bUseVerbosityFilterWhenRecording = bEnable;
	FVisualLogger::SetUseVerbosityFilterWhenRecordingState(bUseVerbosityFilterWhenRecording);
}

void UVisualLoggerSettings::ApplySettings() const
{
	FVisualLogger::SetUseVerbosityFilterWhenRecordingState(bUseVerbosityFilterWhenRecording);
}

void UVisualLoggerSettings::PostInitProperties()
{
	Super::PostInitProperties();
	ApplySettings();
}

#if WITH_EDITOR
void UVisualLoggerSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Skip on interactive (mid-edit) events; only act on commits. Same rationale as UVisualLoggerUserSettings::PostEditChangeProperty.
	if (PropertyChangedEvent.ChangeType == EPropertyChangeType::Interactive)
	{
		return;
	}

	ApplySettings();

	// DefaultRecordingStates is consumed by UVisualLoggerUserSettings::ApplySettings (merge: project default seeds, user override overlays).
	// Editing the project map alone does not propagate to the runtime registry unless we trigger that merge here.
	// Without this, a user who edits the project Default map but has no user override sees the registry remain at the previous DefaultWord baseline until they touch the user-side settings.
	UVisualLoggerUserSettings* UserSettings = GetMutableDefault<UVisualLoggerUserSettings>();
	if (UserSettings != nullptr)
	{
		UserSettings->ApplySettings();
	}
}
#endif // WITH_EDITOR

#endif // UE_DEBUG_RECORDING_ENABLED
