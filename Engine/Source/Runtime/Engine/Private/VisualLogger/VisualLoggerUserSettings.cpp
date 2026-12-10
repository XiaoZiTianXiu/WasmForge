// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VisualLogger/VisualLoggerUserSettings.h"

#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
#include "Misc/CoreDelegates.h"
#include "Misc/CoreMiscDefines.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "VisualLogger/VisualLogger.h"
#include "VisualLogger/VisualLoggerCategoryFilter.h"
#include "VisualLogger/VisualLoggerSettings.h"

namespace UE::VisualLogger::Private
{
	// Shared "no user/project override" baseline used by both PushDefault*StateToRegistry helpers below.
	// Matches the registry's fresh-registration semantics, so resetting a category reverts to the same word the runtime would assign on first touch.
	static constexpr FCategoryFilterPackedState DefaultPackedState{};

// All helpers below ultimately invoke AUTORTFM_DISABLE'd FVisualLogger statics or SaveConfig; matching the convention used for the public member setters in this class.
AUTORTFM_DISABLE_BEGIN

#if UE_DEBUG_RECORDING_ENABLED
	// Commit the three recording-side fields (ShouldRecord / RecordingMaxVerbosity / RecordLabel) into the FVisualLogger runtime registry as one unit.
	// Keeps the three setters in lockstep so a future field addition only needs to land here, not at every "push merged / effective state" call site.
	static void PushRecordingStateToRegistry(const FName Name, const FVisualLoggerCategoryRecordingState& State)
	{
		FVisualLogger::SetCategoryShouldRecord(Name, State.bShouldRecord);
		FVisualLogger::SetCategoryRecordingVerbosity(Name, State.GetRecordingMaxVerbosity());
		FVisualLogger::SetCategoryRecordLabel(Name, State.bRecordLabel);
	}

	// Push the registry-baseline (FCategoryFilterPackedState::DefaultWord) recording state for a category.
	// Used when neither user nor project map has an entry.
	static void PushDefaultRecordingStateToRegistry(const FName Name)
	{
		FVisualLogger::SetCategoryShouldRecord(Name, DefaultPackedState.ShouldRecord());
		FVisualLogger::SetCategoryRecordingVerbosity(Name, DefaultPackedState.GetRecordingMaxVerbosity());
		FVisualLogger::SetCategoryRecordLabel(Name, DefaultPackedState.ShouldRecordLabel());
	}
#endif // UE_DEBUG_RECORDING_ENABLED

#if UE_DEBUG_RENDERING_ENABLED
	// Render-side counterpart to PushRecordingStateToRegistry.
	// Same three-setter lockstep contract for the display-side fields.
	static void PushRenderStateToRegistry(const FName Name, const FVisualLoggerCategoryDisplayState& State)
	{
		FVisualLogger::SetCategoryShouldRender(Name, State.bShouldRender);
		FVisualLogger::SetCategoryRenderingVerbosity(Name, State.GetRenderingMaxVerbosity());
		FVisualLogger::SetCategoryRenderLabel(Name, State.bRenderLabel);
	}

	static void PushDefaultRenderStateToRegistry(const FName Name)
	{
		FVisualLogger::SetCategoryShouldRender(Name, DefaultPackedState.ShouldRender());
		FVisualLogger::SetCategoryRenderingVerbosity(Name, DefaultPackedState.GetRenderingMaxVerbosity());
		FVisualLogger::SetCategoryRenderLabel(Name, DefaultPackedState.ShouldRenderLabel());
	}
#endif // UE_DEBUG_RENDERING_ENABLED

AUTORTFM_DISABLE_END
} // namespace UE::VisualLogger::Private

void UVisualLoggerUserSettings::ApplySettings() const
{
	// Snapshot the registry once up front so the reset passes in each side can revert categories whose settings entry was just removed.
	// Without this, removing an entry from either map (display or recording) would leave the registry holding the previously applied value forever
	// - the per-side push loops would not see the category and so would not overwrite it.
	TArray<TPair<FName, uint32>> Registered;
	FVisualLogger::SnapshotCategoryFilters(Registered);

#if UE_DEBUG_RENDERING_ENABLED
	ApplyRenderSettings(Registered);
#endif
#if UE_DEBUG_RECORDING_ENABLED
	ApplyRecordingSettings(Registered);
#endif
}

#if UE_DEBUG_RENDERING_ENABLED
void UVisualLoggerUserSettings::ApplyRenderSettings(const TArray<TPair<FName, uint32>>& Registered) const
{
	using namespace UE::VisualLogger::Private;

	// Push the primary toggle into the runtime atomic so the saved value wins over the runtime default (false) at editor startup.
	FVisualLogger::SetUseVerbosityFilterWhenRenderingState(bUseVerbosityFilterWhenRendering);

	// Hydrate the runtime registry from persisted display state so saved gates apply from frame 0,
	// before the registry's DefaultWord (record on, render off) can diverge from a user override.
	for (const TPair<FName, FVisualLoggerCategoryDisplayState>& Entry : DisplayCategoryStates)
	{
		PushRenderStateToRegistry(Entry.Key, Entry.Value);
	}

	// Reset render bits on categories that are registered but no longer in DisplayCategoryStates (entry removed via the editor UI or console).
	// Render side has no project-tier counterpart, so a category absent from the user map has no override anywhere and falls back to DefaultWord.
	for (const TPair<FName, uint32>& Row : Registered)
	{
		if (!DisplayCategoryStates.Contains(Row.Key))
		{
			PushDefaultRenderStateToRegistry(Row.Key);
		}
	}
}
#endif // UE_DEBUG_RENDERING_ENABLED

#if UE_DEBUG_RECORDING_ENABLED
void UVisualLoggerUserSettings::ApplyRecordingSettings(const TArray<TPair<FName, uint32>>& Registered) const
{
	using namespace UE::VisualLogger::Private;

	// Recording-side merge: project default seeds, user override wins. Drive from this class so we don't depend on
	// PostInitProperties order between the two settings CDOs (UDeveloperSettings does not guarantee a deterministic order across classes).
	//
	// Build the merged map first (project + user override).
	const UVisualLoggerSettings* ProjectSettings = GetDefault<UVisualLoggerSettings>();
	TMap<FName, FVisualLoggerCategoryRecordingState> Merged = ProjectSettings ? ProjectSettings->DefaultRecordingStates : TMap<FName, FVisualLoggerCategoryRecordingState>{};
	for (const TPair<FName, FVisualLoggerCategoryRecordingState>& UserEntry : RecordingCategoryStates)
	{
		Merged.Add(UserEntry.Key, UserEntry.Value);
	}

	// Push the merged value for every category that has one.
	for (const TPair<FName, FVisualLoggerCategoryRecordingState>& Entry : Merged)
	{
		PushRecordingStateToRegistry(Entry.Key, Entry.Value);
	}

	// Reset record bits on categories that have NO entry in either project or user maps but ARE registered.
	// Resetting to FCategoryFilterPackedState::DefaultWord mirrors the "fresh registration baseline" the registry would assign on first touch,
	// which is the right semantic when the user has expressed "I have no preference for this category".
	for (const TPair<FName, uint32>& Row : Registered)
	{
		if (!Merged.Contains(Row.Key))
		{
			PushDefaultRecordingStateToRegistry(Row.Key);
		}
	}
}
#endif // UE_DEBUG_RECORDING_ENABLED

#if UE_DEBUG_RENDERING_ENABLED
void UVisualLoggerUserSettings::SetUseVerbosityFilterWhenRendering(const bool bEnable)
{
	bUseVerbosityFilterWhenRendering = bEnable;
	FVisualLogger::SetUseVerbosityFilterWhenRenderingState(bUseVerbosityFilterWhenRendering);
	SaveConfig();
}

void UVisualLoggerUserSettings::SetCategoryShouldRender(const FName InCategoryName, const bool bShouldRender, const bool bSaveConfig)
{
	// Parameter prefixed In to avoid shadowing UDeveloperSettings::CategoryName.
	FVisualLoggerCategoryDisplayState& State = DisplayCategoryStates.FindOrAdd(InCategoryName);
	State.bShouldRender = bShouldRender;
	if (bSaveConfig)
	{
		SaveConfig();
	}

	FVisualLogger::SetCategoryShouldRender(InCategoryName, bShouldRender);
}

void UVisualLoggerUserSettings::SetCategoryRenderingVerbosity(const FName InCategoryName, const ELogVerbosity::Type Verbosity, const bool bSaveConfig)
{
	FVisualLoggerCategoryDisplayState& State = DisplayCategoryStates.FindOrAdd(InCategoryName);
	State.SetRenderingMaxVerbosity(Verbosity);
	if (bSaveConfig)
	{
		SaveConfig();
	}

	FVisualLogger::SetCategoryRenderingVerbosity(InCategoryName, Verbosity);
}

void UVisualLoggerUserSettings::SetCategoryShouldRenderLabel(const FName InCategoryName, const bool bShouldRenderLabel, const bool bSaveConfig)
{
	FVisualLoggerCategoryDisplayState& State = DisplayCategoryStates.FindOrAdd(InCategoryName);
	State.bRenderLabel = bShouldRenderLabel;
	if (bSaveConfig)
	{
		SaveConfig();
	}

	FVisualLogger::SetCategoryRenderLabel(InCategoryName, bShouldRenderLabel);
}

const FVisualLoggerCategoryDisplayState* UVisualLoggerUserSettings::FindCategoryDisplayState(const FName InCategoryName) const
{
	return DisplayCategoryStates.Find(InCategoryName);
}
#endif // UE_DEBUG_RENDERING_ENABLED

#if UE_DEBUG_RECORDING_ENABLED
void UVisualLoggerUserSettings::SetCategoryShouldRecord(const FName InCategoryName, const bool bShouldRecord, const bool bSaveConfig)
{
	FVisualLoggerCategoryRecordingState& State = RecordingCategoryStates.FindOrAdd(InCategoryName);
	State.bShouldRecord = bShouldRecord;
	if (bSaveConfig)
	{
		SaveConfig();
	}

	FVisualLogger::SetCategoryShouldRecord(InCategoryName, bShouldRecord);
}

void UVisualLoggerUserSettings::SetCategoryRecordingVerbosity(const FName InCategoryName, const ELogVerbosity::Type Verbosity, const bool bSaveConfig)
{
	FVisualLoggerCategoryRecordingState& State = RecordingCategoryStates.FindOrAdd(InCategoryName);
	State.SetRecordingMaxVerbosity(Verbosity);
	if (bSaveConfig)
	{
		SaveConfig();
	}

	FVisualLogger::SetCategoryRecordingVerbosity(InCategoryName, Verbosity);
}

void UVisualLoggerUserSettings::SetCategoryShouldRecordLabel(const FName InCategoryName, const bool bShouldRecordLabel, const bool bSaveConfig)
{
	FVisualLoggerCategoryRecordingState& State = RecordingCategoryStates.FindOrAdd(InCategoryName);
	State.bRecordLabel = bShouldRecordLabel;
	if (bSaveConfig)
	{
		SaveConfig();
	}

	FVisualLogger::SetCategoryRecordLabel(InCategoryName, bShouldRecordLabel);
}

bool UVisualLoggerUserSettings::ResetCategoryRecordingOverride(const FName InCategoryName, const bool bSaveConfig)
{
	// Drop the user-side row; the next ApplySettings (or the explicit re-push below) re-merges project default + DefaultWord.
	const int32 NumRemoved = RecordingCategoryStates.Remove(InCategoryName);
	if (NumRemoved == 0)
	{
		return false;
	}

	if (bSaveConfig)
	{
		SaveConfig();
	}

	// Re-push the effective state for this single category so the runtime registry reflects the project default (if any) or the registry's DefaultWord immediately.
	using namespace UE::VisualLogger::Private;
	if (const TOptional<FVisualLoggerCategoryRecordingState> Effective = GetEffectiveRecordingState(InCategoryName); Effective.IsSet())
	{
		PushRecordingStateToRegistry(InCategoryName, *Effective);
	}
	else
	{
		// No project default either - revert to the registry's hard-coded baseline.
		PushDefaultRecordingStateToRegistry(InCategoryName);
	}
	return true;
}

void UVisualLoggerUserSettings::ResetAllCategoryRecordingOverrides(const bool bSaveConfig)
{
	if (RecordingCategoryStates.IsEmpty())
	{
		return;
	}
	// Snapshot the affected names BEFORE clearing so we can re-push the post-reset effective state per category.
	TArray<FName> AffectedCategories;
	RecordingCategoryStates.GenerateKeyArray(AffectedCategories);
	RecordingCategoryStates.Reset();
	if (bSaveConfig)
	{
		SaveConfig();
	}

	// RecordingCategoryStates was just Reset()-ed above, so GetEffectiveRecordingState's user-override lookup always misses and falls through to the project-default tier (or nullopt).
	// Shares the lookup/push shape with the single-category ResetCategoryRecordingOverride path.
	using namespace UE::VisualLogger::Private;
	for (const FName Category : AffectedCategories)
	{
		if (const TOptional<FVisualLoggerCategoryRecordingState> Effective = GetEffectiveRecordingState(Category); Effective.IsSet())
		{
			PushRecordingStateToRegistry(Category, *Effective);
		}
		else
		{
			PushDefaultRecordingStateToRegistry(Category);
		}
	}
}

const FVisualLoggerCategoryRecordingState* UVisualLoggerUserSettings::FindCategoryRecordingState(const FName InCategoryName) const
{
	return RecordingCategoryStates.Find(InCategoryName);
}

TOptional<FVisualLoggerCategoryRecordingState> UVisualLoggerUserSettings::GetEffectiveRecordingState(const FName InCategoryName) const
{
	// User override wins; otherwise project default; otherwise nullopt (caller falls back to DefaultWord).
	if (const FVisualLoggerCategoryRecordingState* UserEntry = RecordingCategoryStates.Find(InCategoryName))
	{
		return *UserEntry;
	}
	if (const UVisualLoggerSettings* ProjectSettings = GetDefault<UVisualLoggerSettings>())
	{
		if (const FVisualLoggerCategoryRecordingState* ProjectEntry = ProjectSettings->DefaultRecordingStates.Find(InCategoryName))
		{
			return *ProjectEntry;
		}
	}
	return {};
}
#endif // UE_DEBUG_RECORDING_ENABLED

void UVisualLoggerUserSettings::PostInitProperties()
{
	Super::PostInitProperties();

	// UDeveloperSettings load order across two settings classes is undefined; calling ApplySettings here can read an
	// unhydrated UVisualLoggerSettings::DefaultRecordingStates and silently drop the project-default tier of the merge.
	// Defer the first apply to OnPostEngineInit, by which point every UDeveloperSettings CDO has loaded its config.
	if (HasAnyFlags(RF_ClassDefaultObject) && !GIsRunning)
	{
		FCoreDelegates::GetOnPostEngineInit().AddLambda([WeakThis = TWeakObjectPtr<UVisualLoggerUserSettings>(this)]()
			{
				if (UVisualLoggerUserSettings* This = WeakThis.Get())
				{
					This->ApplySettings();
				}
			});
	}
	else
	{
		ApplySettings();
	}
}

#if WITH_EDITOR
void UVisualLoggerUserSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Skip the bulk apply for transient interactive edits (each keystroke in a text/number field, slider drag, etc.).
	// The TMap key field is the worst offender: typing "LogFoo" fires six Interactive events for the partially-typed FName ('L', 'Lo', 'Log', ...).
	// Without this gate, each one runs the full snapshot + merge + reset, registering the partial FName in the runtime registry as garbage.
	// The reset pass cleans them on the next edit but the registry briefly accumulates partial-typed keys, and the dump command shows whichever partial key was registered last.
	// Wait for the commit (ValueSet / ArrayAdd / ArrayRemove / ArrayClear / Duplicate / Redirected / Unspecified) before pushing to the runtime.
	if (PropertyChangedEvent.ChangeType != EPropertyChangeType::Interactive)
	{
		ApplySettings();
	}
}
#endif // WITH_EDITOR

#endif // UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
