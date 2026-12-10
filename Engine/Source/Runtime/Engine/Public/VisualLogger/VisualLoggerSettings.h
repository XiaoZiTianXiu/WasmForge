// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AutoRTFM.h"
#include "Containers/Map.h"
#include "Engine/DeveloperSettings.h"
#include "Logging/LogVerbosity.h"
#include "UObject/NameTypes.h"
#include "VisualLoggerDefines.h"
#include "VisualLoggerSettings.generated.h"

#define UE_API ENGINE_API

/**
 * Persistent per-category recording state for the Visual Logger record path.
 *
 * Mirrors a subset of the runtime UE::VisualLogger::FCategoryFilter bits (recording side only).
 * Two storage tiers consume this struct:
 *   - UVisualLoggerSettings::DefaultRecordingStates (project-wide, source-controlled DefaultVisualLogger.ini).
 *   - UVisualLoggerUserSettings::RecordingCategoryStates (per-user override, EditorPerProjectUserSettings.ini).
 *
 * Merge semantics (applied by UVisualLoggerUserSettings::ApplySettings):
 *   - User-override entry for a category wins if present.
 *   - Otherwise the project-default entry wins if present.
 *   - Otherwise the registry's hard-coded FCategoryFilterPackedState::DefaultWord applies (bShouldRecord = true, bRecordLabel = true, RecordingMaxVerbosity = All).
 */
USTRUCT()
struct FVisualLoggerCategoryRecordingState
{
	GENERATED_BODY()

	/** Whether VLog entries for this category should be recorded. */
	UPROPERTY(EditAnywhere, Category = "Visual Logger")
	bool bShouldRecord = true;

	/** Per-category verbosity cap for recording. Stored as uint8 because UPROPERTY does not allow ELogVerbosity::Type directly. */
	UPROPERTY(EditAnywhere, Category = "Visual Logger")
	uint8 RecordingMaxVerbosity = static_cast<uint8>(ELogVerbosity::All);

	/** Whether to record the formatted label string alongside the entry. */
	UPROPERTY(EditAnywhere, Category = "Visual Logger")
	bool bRecordLabel = true;

	ELogVerbosity::Type GetRecordingMaxVerbosity() const
	{
		return static_cast<ELogVerbosity::Type>(RecordingMaxVerbosity);
	}

	void SetRecordingMaxVerbosity(const ELogVerbosity::Type InVerbosity)
	{
		RecordingMaxVerbosity = static_cast<uint8>(InVerbosity);
	}
};

/**
 * Project-wide Visual Logger behavioral policy.
 * Lives in `<Project>/Config/DefaultVisualLogger.ini` (defaultconfig) so policy bits like bUseVerbosityFilterWhenRecording
 * are shared via source control and travel with cooked builds.
 *
 * Per-USER per-category display state (which categories to render, label gates, render verbosity caps) lives in
 * the sibling UVisualLoggerUserSettings class (Config = EditorPerProjectUserSettings) so each developer's filter tuning stays local.
 *
 * Per-category recording state has two tiers:
 *   - DefaultRecordingStates (here, project-wide) provides per-category defaults that ship with the project.
 *   - UVisualLoggerUserSettings::RecordingCategoryStates lets each developer override locally without modifying source control.
 * UVisualLoggerUserSettings owns the merge during hydration; this class is purely passive storage for the project tier.
 */
UCLASS(MinimalAPI, config = VisualLogger, defaultconfig, DisplayName = "VisualLogger")
class UVisualLoggerSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:

	UVisualLoggerSettings() = default;

	/**
	 * Whether logging functions based on LogCategories should record an entry based on the category active verbosity level.
	 * This reduces the amount of recorded entries which directly improves performance when using VisualLogger in an active session (i.e., PIE)
	 * This also implies that the verbosity of the desired categories needs to be set accordingly before, or during, the recording.
	 * Default behavior (false) is to record all entries and the verbosity based filtering is only used inside the tool when analysing the recording.
	 *
	 * EditCondition gates the UI on bIsRecordingSupportedInBuild (driven by UE_DEBUG_RECORDING_ENABLED at construction time) so the toggle
	 * is hidden in builds where the underlying state machinery is compiled out.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Recording", meta = (EditCondition = "bIsRecordingSupportedInBuild", EditConditionHides))
	bool bUseVerbosityFilterWhenRecording = false;

	/**
	 * Project-wide per-category recording defaults.
	 * Each entry seeds the runtime registry at startup; a user can override individual entries via UVisualLoggerUserSettings::RecordingCategoryStates.
	 * Edited via Project Settings > VisualLogger > Recording > Default Recording States.
	 *
	 * "Missing entry" semantics: a category absent from BOTH this map AND the user-side override falls back to FCategoryFilterPackedState::DefaultWord
	 * (bShouldRecord = true, bRecordLabel = true, RecordingMaxVerbosity = All) at registry first-touch.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Recording", meta = (EditCondition = "bIsRecordingSupportedInBuild", EditConditionHides))
	TMap<FName, FVisualLoggerCategoryRecordingState> DefaultRecordingStates;

	/**
	 * Driven by UE_DEBUG_RECORDING_ENABLED at construction time.
	 * Transient so it does not roundtrip through DefaultEngine.ini.
	 * Used as the EditCondition for bUseVerbosityFilterWhenRecording.
	 */
	UPROPERTY(Transient)
	bool bIsRecordingSupportedInBuild = UE_DEBUG_RECORDING_ENABLED;

#if UE_DEBUG_RECORDING_ENABLED
	//~ AUTORTFM_DISABLE on every entry point that ultimately calls AUTORTFM_DISABLE'd FVisualLogger setters or UVisualLoggerUserSettings::ApplySettings.
	//~ Matches the symmetric annotations on UVisualLoggerUserSettings. Without these, PostEditChangeProperty fails closed-code analysis (calls UVisualLoggerUserSettings::ApplySettings which is disabled).
	AUTORTFM_DISABLE UE_API void SetUseVerbosityFilterWhenRecording(bool bEnable);

	/**
	 * Push bUseVerbosityFilterWhenRecording into FVisualLogger::bUseVerbosityFilterWhenRecording.
	 * Called from PostInitProperties (load-time, so the saved config wins over the runtime default at editor startup) and from PostEditChangeProperty
	 * (so Editor Preferences edits take effect immediately).
	 *
	 * Note: the immediate-render toggle is owned by the vislog.ImmediateRender CVar (single source of truth) and is not mirrored on this class.
	 */
	AUTORTFM_DISABLE UE_API void ApplySettings() const;

protected:
	AUTORTFM_DISABLE UE_API virtual void PostInitProperties() override;

#if WITH_EDITOR
	AUTORTFM_DISABLE UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif // WITH_EDITOR
#endif // UE_DEBUG_RECORDING_ENABLED
};

#undef UE_API
