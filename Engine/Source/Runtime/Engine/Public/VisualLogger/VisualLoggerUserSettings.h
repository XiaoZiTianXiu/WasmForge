// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AutoRTFM.h"
#include "Containers/Map.h"
#include "Engine/DeveloperSettings.h"
#include "Misc/Optional.h"
#include "VisualLogger/VisualLoggerDefines.h"
#include "VisualLogger/VisualLoggerSettings.h"
#include "VisualLoggerUserSettings.generated.h"

#define UE_API ENGINE_API

/**
 * Persistent per-category display state for the Visual Logger immediate-render path and trace-replay.
 *
 * Mirrors a subset of the runtime UE::VisualLogger::FCategoryFilter bits (rendering side only).
 * The recording-side fields stay remote-authoritative and are not stored here - they live in the runtime registry and are mutated through the message-bus filter commands.
 *
 * Keyed by category FName on UVisualLoggerUserSettings::DisplayCategoryStates.
 * A missing entry is treated as bShouldRender = false (the category is hidden by the immediate-render and trace-replay paths).
 */
USTRUCT()
struct FVisualLoggerCategoryDisplayState
{
	GENERATED_BODY()

	/** Whether VLog entries for this category should be drawn (immediate-render and trace-replay). */
	UPROPERTY(EditAnywhere, Category = "Visual Logger")
	bool bShouldRender = true;

	/** Per-category verbosity cap for rendering. Stored as uint8 because UPROPERTY does not allow ELogVerbosity::Type directly. */
	UPROPERTY(EditAnywhere, Category = "Visual Logger")
	uint8 RenderingMaxVerbosity = static_cast<uint8>(ELogVerbosity::Display);

	/** Whether to draw the formatted label string alongside the rendered shape. */
	UPROPERTY(EditAnywhere, Category = "Visual Logger")
	bool bRenderLabel = false;

	ELogVerbosity::Type GetRenderingMaxVerbosity() const
	{
		return static_cast<ELogVerbosity::Type>(RenderingMaxVerbosity);
	}

	void SetRenderingMaxVerbosity(const ELogVerbosity::Type InVerbosity)
	{
		RenderingMaxVerbosity = static_cast<uint8>(InVerbosity);
	}
};

/**
 * Per-user, per-project Visual Logger filter preferences.
 *
 * Stored in `<Project>/Saved/Config/<Platform>/EditorPerProjectUserSettings.ini` so each developer's preferences stay local and are NOT shared via source control.
 * Counterpart to UVisualLoggerSettings, which owns project-wide *behavioral* policy (defaultconfig, checked in) such as bUseVerbosityFilterWhenRecording.
 */
UCLASS(MinimalAPI, Config = EditorPerProjectUserSettings, DisplayName = "VisualLogger (User)")
class UVisualLoggerUserSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:

	UVisualLoggerUserSettings() = default;

	/**
	 * Primary switch for the immediate-render and trace-replay display paths.
	 * When false (default), every VLog shape is drawn regardless of the per-category Display column - i.e. the per-category gates stored in DisplayCategoryStates are bypassed and trace-replay renders everything.
	 * When true, both paths honor the per-category bShouldRender bit and RenderingMaxVerbosity cap.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Display", meta = (EditCondition = "bIsRenderingSupportedInBuild", EditConditionHides))
	bool bUseVerbosityFilterWhenRendering = false;

	/**
	 * Driven by UE_DEBUG_RENDERING_ENABLED at construction time.
	 * Transient so it does not roundtrip through the user ini.
	 * Used as the EditCondition for bUseVerbosityFilterWhenRendering.
	 */
	UPROPERTY(Transient)
	bool bIsRenderingSupportedInBuild = UE_DEBUG_RENDERING_ENABLED;

	/**
	 * Per-category display state for the immediate-render (FVisualLogger) and trace-replay paths.
	 *
	 * ApplySettings (PostInitProperties / PostEditChangeProperty) walks this map and pushes each entry into the FVisualLogger runtime registry so the live filters honor the saved state.
	 *
	 * "Missing entry" semantics are uniform across both consumers:
	 *  - **Direct consumers** of this map (RewindDebugger trace-replay MatchCategoryFilters, the SLogCategoryFilter row getters): missing entry => bShouldRender = false.
	 *  - **FVisualLogger runtime registry**: first-touch boots from FCategoryFilterPackedState::DefaultWord, which sets bShouldRender = false / bShouldRecord = true (see VisualLoggerCategoryFilter.h).
	 *
	 * Net effect: a brand-new category is hidden in both the immediate-render and trace-replay paths until the user opts in via the filter widget.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Display")
	TMap<FName, FVisualLoggerCategoryDisplayState> DisplayCategoryStates;

	/**
	 * Per-user per-category recording-side override.
	 * Layered on top of UVisualLoggerSettings::DefaultRecordingStates: at ApplySettings time we walk the project map first then overlay this map,
	 * so a user entry for a given category wins; categories absent from both maps fall back to FCategoryFilterPackedState::DefaultWord at registry first-touch.
	 * @note: this map is NOT source-controlled (lives in the user ini). To distribute recording defaults across the team,
	 * edit UVisualLoggerSettings::DefaultRecordingStates instead.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Recording", meta = (EditCondition = "bIsRecordingSupportedInBuild", EditConditionHides))
	TMap<FName, FVisualLoggerCategoryRecordingState> RecordingCategoryStates;

	/**
	 * Driven by UE_DEBUG_RECORDING_ENABLED at construction time.
	 * Transient so it does not roundtrip through the user ini.
	 * Used as the EditCondition for the recording-side override map above.
	 */
	UPROPERTY(Transient)
	bool bIsRecordingSupportedInBuild = UE_DEBUG_RECORDING_ENABLED;

#if UE_DEBUG_RECORDING_ENABLED
	//~ Recording-side setters that ultimately invoke AUTORTFM_DISABLE'd FVisualLogger statics and may call SaveConfig (file I/O, not rollback-safe).
	//~ Pure-read helpers (FindCategoryRecordingState / GetEffectiveRecordingState) are NOT annotated - they only read TMap entries and never touch FVisualLogger.

	/**
	 * Per-category recording mutators (user-override side).
	 * Each writes the change into RecordingCategoryStates and mirrors the new value into the FVisualLogger runtime registry.
	 *
	 * bSaveConfig (default true) controls whether the change is persisted to ini immediately.
	 * Bulk callers (SLogCategoryFilter's filtered fan-out) pass false to avoid one ini write per row and call SaveConfig once at the end of the loop.
	 */
	AUTORTFM_DISABLE UE_API void SetCategoryShouldRecord(FName CategoryName, bool bShouldRecord, bool bSaveConfig = true);
	AUTORTFM_DISABLE UE_API void SetCategoryRecordingVerbosity(FName CategoryName, ELogVerbosity::Type Verbosity, bool bSaveConfig = true);
	AUTORTFM_DISABLE UE_API void SetCategoryShouldRecordLabel(FName CategoryName, bool bShouldRecordLabel, bool bSaveConfig = true);

	/**
	 * Remove the user override for a category, falling back to the project default (UVisualLoggerSettings::DefaultRecordingStates)
	 * or the registry's hard-coded DefaultWord if neither map has an entry.
	 * Re-applies the merged state to the runtime registry immediately.
	 * @return true if a user entry was actually removed; false if no override existed.
	 */
	AUTORTFM_DISABLE UE_API bool ResetCategoryRecordingOverride(FName CategoryName, bool bSaveConfig = true);

	/**
	 * Remove every user-side recording override at once. Re-applies the merged state for every affected category.
	 * @param bSaveConfig (default true) controls whether the change is persisted to ini immediately - mirrors the per-row Set* and singular Reset signatures
	 * so bulk callers can fan out and SaveConfig once at the end of the loop.
	 */
	AUTORTFM_DISABLE UE_API void ResetAllCategoryRecordingOverrides(bool bSaveConfig = true);

	/** Returns nullptr if the category has no stored user-side override. The project default (if any) is reachable via GetDefault<UVisualLoggerSettings>()->DefaultRecordingStates.Find(...). */
	UE_API const FVisualLoggerCategoryRecordingState* FindCategoryRecordingState(FName CategoryName) const;

	/**
	 * Merge of project default + user override for a single category.
	 * Returns nullopt if neither map has an entry (caller should fall back to FCategoryFilterPackedState::DefaultWord).
	 */
	UE_API TOptional<FVisualLoggerCategoryRecordingState> GetEffectiveRecordingState(FName CategoryName) const;
#endif // UE_DEBUG_RECORDING_ENABLED

#if UE_DEBUG_RENDERING_ENABLED
	//~ Render-side setters - same AutoRTFM contract as the recording-side block above (call AUTORTFM_DISABLE'd FVisualLogger statics and/or SaveConfig).

	/**
	 * Primary "use display filters" toggle setter.
	 * Writes the UPROPERTY, mirrors into FVisualLogger::bUseVerbosityFilterWhenRendering (the runtime source of truth read by ResolveAndCheckFilter / MatchCategoryFilters),
	 * and persists via SaveConfig so the value survives editor restarts.
	 */
	AUTORTFM_DISABLE UE_API void SetUseVerbosityFilterWhenRendering(bool bEnable);

	/**
	 * Per-category display mutators.
	 * Each writes the change into DisplayCategoryStates and mirrors the new value into the FVisualLogger runtime registry so the immediate-render path picks it up without requiring an editor restart.
	 *
	 * @param bSaveConfig (default true) controls whether the change is persisted to ini immediately.
	 * Bulk callers (SLogCategoryFilter's filtered fan-out) pass false to avoid one ini write per row and call SaveConfig once at the end of the loop.
	 */
	AUTORTFM_DISABLE UE_API void SetCategoryShouldRender(FName CategoryName, bool bShouldRender, bool bSaveConfig = true);
	AUTORTFM_DISABLE UE_API void SetCategoryRenderingVerbosity(FName CategoryName, ELogVerbosity::Type Verbosity, bool bSaveConfig = true);
	AUTORTFM_DISABLE UE_API void SetCategoryShouldRenderLabel(FName CategoryName, bool bShouldRenderLabel, bool bSaveConfig = true);

	/** Returns nullptr if the category has no stored display state. */
	UE_API const FVisualLoggerCategoryDisplayState* FindCategoryDisplayState(FName CategoryName) const;

#endif // UE_DEBUG_RENDERING_ENABLED

#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
	//~ Cross-cutting entry points.
	//~ Same AutoRTFM contract as the per-side blocks above (per-declaration AUTORTFM_DISABLE because the attribute cannot live inside a class body via the BEGIN/END pragma).
	/**
	 * Hydrate the FVisualLogger runtime registry from saved state. Called from PostInitProperties at startup and from PostEditChangeProperty on UI edits.
	 *
	 * Drives the recording-side merge: UVisualLoggerSettings::DefaultRecordingStates seeds, then RecordingCategoryStates overlays the user override.
	 * The render-side walks DisplayCategoryStates directly (no project-tier counterpart exists today).
	 * Both global toggles (bUseVerbosityFilterWhenRecording / Rendering) are pushed to the runtime atomics in the corresponding gate.
	 */
	AUTORTFM_DISABLE UE_API void ApplySettings() const;

protected:
	AUTORTFM_DISABLE UE_API virtual void PostInitProperties() override;

#if WITH_EDITOR
	AUTORTFM_DISABLE UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif // WITH_EDITOR

private:
	//~ Per-side helpers invoked by ApplySettings; each owns one #if-gated map and shares the Registered snapshot so SnapshotCategoryFilters runs once per apply.
#if UE_DEBUG_RENDERING_ENABLED
	AUTORTFM_DISABLE void ApplyRenderSettings(const TArray<TPair<FName, uint32>>& Registered) const;
#endif
#if UE_DEBUG_RECORDING_ENABLED
	AUTORTFM_DISABLE void ApplyRecordingSettings(const TArray<TPair<FName, uint32>>& Registered) const;
#endif
#endif // UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
};

#undef UE_API
