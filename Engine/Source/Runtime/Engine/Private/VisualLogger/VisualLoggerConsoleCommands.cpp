// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VisualLogger/VisualLoggerDefines.h"

#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED

#include "Async/Async.h"
#include "Async/ParallelFor.h"
#include "AutoRTFM.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Logging/LogVerbosity.h"
#include "Misc/CString.h"
#include "Misc/Optional.h"
#include "Misc/OutputDevice.h"
#include "UObject/Package.h"
#include "VisualLogger/VisualLogger.h"
#include "VisualLogger/VisualLoggerCategoryFilter.h"
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
// Always included alongside UVisualLoggerUserSettings below because both sides need to read the project map.
#include "VisualLogger/VisualLoggerSettings.h"
#include "VisualLogger/VisualLoggerUserSettings.h"
#endif

// =============================================================================
// vislog.* console variables and commands - quick reference
// =============================================================================
// Primary toggles defined in this file:
//   vislog.ImmediateRender                          CVar.    Forward shape macros to IVisualLoggerImmediateRenderSink subscribers.
//   vislog.ActivateVerbosityFilterWhenRendering     Command. Honor per-category RenderingMaxVerbosity in the immediate-render path.
//   vislog.DeactivateVerbosityFilterWhenRendering   Command. Inverse.
//   vislog.ActivateVerbosityFilterWhenRecording     Command. Recording-side equivalent.
//   vislog.DeactivateVerbosityFilterWhenRecording   Command. Inverse.
//
// vislog.filter.* commands (per-category and bulk filter surface, defined in the namespace below):
//   vislog.filter.record           <Cat> <bool>     Per-category recording on/off (user-persisted override).
//   vislog.filter.render           <Cat> <bool>     Per-category rendering on/off (user-persisted override).
//   vislog.filter.recordVerbosity  <Cat> <V>        Per-category recording verbosity cap.
//   vislog.filter.renderVerbosity  <Cat> <V>        Per-category rendering verbosity cap.
//   vislog.filter.recordLabels     <Cat> <bool>     Per-category record-labels bit.
//   vislog.filter.renderLabels     <Cat> <bool>     Per-category render-labels bit.
//   vislog.filter.recordReset      <Cat>            Drop a single user override (returns to project default).
//   vislog.filter.recordResetAll                    Drop every user override.
//   vislog.filter.setAllRecord          <bool>      Bulk on/off for every category (recording).
//   vislog.filter.setAllRender          <bool>      Bulk on/off for every category (rendering).
//   vislog.filter.setAllRecordLabels    <bool>      Bulk on/off for every category (record-label bit).
//   vislog.filter.setAllRenderLabels    <bool>      Bulk on/off for every category (render-label bit).
//   vislog.filter.setAllRecordVerbosity <V>         Bulk verbosity cap across every category (recording).
//   vislog.filter.setAllRenderVerbosity <V>         Bulk verbosity cap across every category (rendering).
//   vislog.filter.reset                             Clear the runtime registry (project defaults preserved).
//   vislog.filter.dump [substring]                  Print the current category snapshot (filtered by substring).
//
// Related CVars defined elsewhere:
//   UE.DebugDraw.Label.Enabled        DebugDrawLabelPool  Primary switch for debug-shape labels.
//   UE.DebugDraw.Label.MaxPerFrame
//   UE.DebugDraw.Label.MaxSlots
//   UE.DebugDraw.Label.LogStats       DebugDrawLabelPool  Runtime label render-path tuning + telemetry.
//   UE.DebugDraw.Text.MaxDistance     DebugDrawModule     Shared distance ceiling for both DebugDraw::Text callers and the VLog label early-cull.
// =============================================================================

// Top-level VLog console variables and commands.
// The vislog.filter.* sub-namespace below owns the per-category and bulk filter surface; this section owns the legacy and per-output toggles.
//
// AUTORTFM_DISABLE_BEGIN propagates AUTORTFM_DISABLE to every function (including console-command lambdas) declared between BEGIN and END.
// All commands here ultimately call AUTORTFM_DISABLE'd FCategoryFilterRegistry / FVisualLogger setters; tagging the lambdas matches the contract.
// Console commands are never reachable from inside an AutoRTFM transaction by construction (FAutoConsoleCommand* dispatch is game-thread, open code).
namespace UE::VisualLogger
{
AUTORTFM_DISABLE_BEGIN

#if UE_DEBUG_RENDERING_ENABLED

// Runtime "immediate-render" mode: shape macros forward raw shape args to every registered IVisualLoggerImmediateRenderSink in addition to (or instead of) building an FVisualLogEntry.
// "Immediate" because shapes draw as-they-happen rather than only during playback - the recording pipeline is unaffected and remains independently controllable, so the two modes compose.
//
// vislog.ImmediateRender is the single source of truth for the runtime toggle:
//   - Settable from DefaultEngine.ini's [ConsoleVariables] section, per-platform .ini files, the in-editor console, command-line -execcmds=, or programmatically.
//   - No UPROPERTY mirror in UVisualLoggerSettings (intentional, to avoid splitting the configuration story across the [/Script/...] and [ConsoleVariables] ini sections).
static TAutoConsoleVariable<bool> CVarImmediateRender(
	TEXT("vislog.ImmediateRender"),
	false,
	TEXT("Enable the FVisualLogger immediate-render runtime mode.\n")
	TEXT("When true, shape macros forward to every registered IVisualLoggerImmediateRenderSink in addition to (or instead of) the recording pipeline.\n")
	TEXT("Independent of the recording state - the two compose."),
	FConsoleVariableDelegate::CreateLambda([](const IConsoleVariable* Var)
		{
			FVisualLogger::SetImmediateRenderEnabled(Var->GetBool());
		}),
	ECVF_Default);

// Immediate-render primary verbosity-filter toggle.
// Mirrors the recording-side pair below.
// When ACTIVE, immediate-render honors the per-category RenderingMaxVerbosity cap (seeded from FLogCategoryBase::GetVerbosity() at first touch).
// When INACTIVE (default), every verbosity is dispatched to the immediate-render sinks regardless of category state.
// Routes through UVisualLoggerUserSettings so the value persists to the user's EditorPerProjectUserSettings.ini and survives editor restarts.
static FAutoConsoleCommandWithOutputDevice CmdActivateVerbosityFilterWhenRendering(
	TEXT("vislog.ActivateVerbosityFilterWhenRendering"),
	TEXT("Active log category verbosity will be used to filter out shapes for the immediate-render path.\n"),
	FConsoleCommandWithOutputDeviceDelegate::CreateLambda([](FOutputDevice& OutputDevice)
		{
			GetMutableDefault<UVisualLoggerUserSettings>()->SetUseVerbosityFilterWhenRendering(true);
			OutputDevice.Log(ELogVerbosity::Log, TEXT("LogCategory verbosity based filtering for the immediate-render path is now 'ACTIVE'"));
		}),
	ECVF_Default);

static FAutoConsoleCommandWithOutputDevice CmdDeactivateVerbosityFilterWhenRendering(
	TEXT("vislog.DeactivateVerbosityFilterWhenRendering"),
	TEXT("Log category verbosity is deactivated for the immediate-render path and every shape is drawn.\n"),
	FConsoleCommandWithOutputDeviceDelegate::CreateLambda([](FOutputDevice& OutputDevice)
		{
			GetMutableDefault<UVisualLoggerUserSettings>()->SetUseVerbosityFilterWhenRendering(false);
			OutputDevice.Log(ELogVerbosity::Log, TEXT("LogCategory verbosity based filtering for the immediate-render path is now 'INACTIVE'"));
		}),
	ECVF_Default);

#endif // UE_DEBUG_RENDERING_ENABLED

#if UE_DEBUG_RECORDING_ENABLED

// Recording-side primary verbosity-filter toggle.
// Routes through UVisualLoggerSettings so the value is mirrored into the persistent settings UPROPERTY and surfaced on the wire via FVisualLoggerFilterSnapshotResponseMessage.bUseVerbosityFilterWhenRecording, letting controller sessions hydrate the same toggle in one round-trip without an extra status query.
static FAutoConsoleCommandWithOutputDevice CmdActivateVerbosityFilterWhenRecording(
	TEXT("vislog.ActivateVerbosityFilterWhenRecording"),
	TEXT("Active log category verbosity will be used to filter out entries to record.\n"),
	FConsoleCommandWithOutputDeviceDelegate::CreateLambda([](FOutputDevice& OutputDevice)
		{
			GetMutableDefault<UVisualLoggerSettings>()->SetUseVerbosityFilterWhenRecording(true);
			check(FVisualLogger::IsUsingVerbosityFilterWhenRecording());

			OutputDevice.Log(ELogVerbosity::Log, TEXT("LogCategory verbosity based filtering is now 'ACTIVE'"));
		}),
	ECVF_Default);

static FAutoConsoleCommandWithOutputDevice CmdDeactivateVerbosityFilterWhenRecording(
	TEXT("vislog.DeactivateVerbosityFilterWhenRecording"),
	TEXT("Log category verbosity is deactivated and everything is recorded.\n"),
	FConsoleCommandWithOutputDeviceDelegate::CreateLambda([](FOutputDevice& OutputDevice)
		{
			GetMutableDefault<UVisualLoggerSettings>()->SetUseVerbosityFilterWhenRecording(false);
			check(!FVisualLogger::IsUsingVerbosityFilterWhenRecording());

			OutputDevice.Log(ELogVerbosity::Log, TEXT("LogCategory verbosity based filtering is now 'INACTIVE'"));
		}),
	ECVF_Default);

#endif // UE_DEBUG_RECORDING_ENABLED

AUTORTFM_DISABLE_END
} // namespace UE::VisualLogger

// vislog.filter.* console commands.
// All console commands route through the FVisualLogger::SetCategory* setters, which delegate to UE::VisualLogger::FCategoryFilterRegistry::ApplyPerCategory.
// The CVar surface mirrors the per-category and bulk APIs one-to-one and is the primary way to test the new filtering layer.
namespace UE::VisualLogger::Filter::ConsoleCommands
{
AUTORTFM_DISABLE_BEGIN
	// Parsers return TOptional so failure is in the type rather than an out-param.
	// Unset means "could not parse" - callers warn and bail.
	// This keeps both parsers' contract symmetric and closes the legacy ParseVerbosity gap where garbage was silently clamped to NoLogging via Atoi.
	static TOptional<ELogVerbosity::Type> ParseVerbosity(const FString& Token)
	{
		if (Token.Equals(TEXT("NoLogging"), ESearchCase::IgnoreCase))
		{
			return ELogVerbosity::NoLogging;
		}
		if (Token.Equals(TEXT("Fatal"), ESearchCase::IgnoreCase))
		{
			return ELogVerbosity::Fatal;
		}
		if (Token.Equals(TEXT("Error"), ESearchCase::IgnoreCase))
		{
			return ELogVerbosity::Error;
		}
		if (Token.Equals(TEXT("Warning"), ESearchCase::IgnoreCase))
		{
			return ELogVerbosity::Warning;
		}
		if (Token.Equals(TEXT("Display"), ESearchCase::IgnoreCase))
		{
			return ELogVerbosity::Display;
		}
		if (Token.Equals(TEXT("Log"), ESearchCase::IgnoreCase))
		{
			return ELogVerbosity::Log;
		}
		if (Token.Equals(TEXT("Verbose"), ESearchCase::IgnoreCase))
		{
			return ELogVerbosity::Verbose;
		}
		if (Token.Equals(TEXT("VeryVerbose"), ESearchCase::IgnoreCase))
		{
			return ELogVerbosity::VeryVerbose;
		}
		if (Token.Equals(TEXT("All"), ESearchCase::IgnoreCase))
		{
			return ELogVerbosity::All;
		}

		// Numeric fallback: "0" .. "15" map directly to the ELogVerbosity bit values.
		// An all-digits guard rejects garbage (e.g. "banana") and partial-numeric input (e.g. "1abc") rather than silently coercing it to 0
		// via FCString::Atoi the way the previous implementation did.
		const bool bAllDigits = !Token.IsEmpty() && [&Token]()
		{
			for (int32 CharIndex = 0; CharIndex < Token.Len(); ++CharIndex)
			{
				if (!FChar::IsDigit(Token[CharIndex]))
				{
					return false;
				}
			}
			return true;
		}();
		if (bAllDigits)
		{
			const int32 NumericValue = FCString::Atoi(*Token);
			if (NumericValue >= 0 && NumericValue <= static_cast<int32>(ELogVerbosity::All))
			{
				return static_cast<ELogVerbosity::Type>(NumericValue);
			}
		}
		return {};
	}

	static TOptional<bool> ParseBool(const FString& Token)
	{
		// Strict parse: matches FString::ToBool's named-token vocabulary (True/Yes/On/False/No/Off) but signals failure for unrecognized input by returning
		// an unset TOptional instead of silently mapping to false the way ToBool does via its Atoi fallback.
		if (Token.Equals(TEXT("true"),  ESearchCase::IgnoreCase) ||
			Token.Equals(TEXT("yes"),   ESearchCase::IgnoreCase) ||
			Token.Equals(TEXT("on"),    ESearchCase::IgnoreCase))
		{
			return true;
		}
		if (Token.Equals(TEXT("false"), ESearchCase::IgnoreCase) ||
			Token.Equals(TEXT("no"),    ESearchCase::IgnoreCase) ||
			Token.Equals(TEXT("off"),   ESearchCase::IgnoreCase))
		{
			return false;
		}
		// Numeric branch: documented usage is "<0|1>", so reject any other integer (including negatives like "-1" which LexTryParseString happily accepts).
		// IsNumeric() rejects trailing-garbage tokens like "1abc" that would otherwise parse successfully as 1.
		if (Token.IsNumeric())
		{
			int32 IntValue = 0;
			if (LexTryParseString(IntValue, *Token) && (IntValue == 0 || IntValue == 1))
			{
				return IntValue != 0;
			}
		}
		return {};
	}

	template <typename SetterFunc>
	static void SetCategoryBool(const TArray<FString>& Args, FOutputDevice& Ar, const TCHAR* CmdName, SetterFunc Setter)
	{
		if (Args.Num() != 2)
		{
			Ar.Logf(ELogVerbosity::Warning, TEXT("Usage: %s <Category> <0|1>"), CmdName);
			return;
		}
		const TOptional<bool> Parsed = ParseBool(Args[1]);
		if (!Parsed.IsSet())
		{
			Ar.Logf(ELogVerbosity::Warning, TEXT("%s: cannot parse '%s' as a boolean. Expected 0/1/true/false/yes/no/on/off."), CmdName, *Args[1]);
			return;
		}
		const FName Category(*Args[0]);
		Setter(Category, *Parsed);
		Ar.Logf(ELogVerbosity::Log, TEXT("%s: %s = %s"), CmdName, *Args[0], *Parsed ? TEXT("true") : TEXT("false"));
	}

	template <typename SetterFunc>
	static void SetCategoryVerbosity(const TArray<FString>& Args, FOutputDevice& Ar, const TCHAR* CmdName, SetterFunc Setter)
	{
		if (Args.Num() != 2)
		{
			Ar.Logf(ELogVerbosity::Warning, TEXT("Usage: %s <Category> <Verbosity>"), CmdName);
			return;
		}
		const TOptional<ELogVerbosity::Type> Parsed = ParseVerbosity(Args[1]);
		if (!Parsed.IsSet())
		{
			Ar.Logf(ELogVerbosity::Warning, TEXT("%s: cannot parse '%s' as a verbosity. Expected NoLogging|Fatal|Error|Warning|Display|Log|Verbose|VeryVerbose|All, or a numeric 0..15."), CmdName, *Args[1]);
			return;
		}
		const FName Category(*Args[0]);
		Setter(Category, *Parsed);
		Ar.Logf(ELogVerbosity::Log, TEXT("%s: %s = %s"), CmdName, *Args[0], ToString(*Parsed));
	}

#if UE_DEBUG_RECORDING_ENABLED
	// Record-side commands route through UVisualLoggerUserSettings setters so the change persists as a per-user override on top of
	// UVisualLoggerSettings::DefaultRecordingStates (project-wide defaults). Symmetric with the render-side commands below.
	// A user with no override falls back to the project default; absent that, to FCategoryFilterPackedState::DefaultWord at registry first-touch.
	// vislog.filter.recordReset / recordResetAll drop the user-side override and re-apply the merged baseline.
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdRecord(
		TEXT("vislog.filter.record"),
		TEXT("Usage: vislog.filter.record <Category> <0|1>\nEnable or disable recording for a single VLog category."
		" Persisted per-user to UVisualLoggerUserSettings::RecordingCategoryStates (overrides UVisualLoggerSettings::DefaultRecordingStates)."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
			{
				SetCategoryBool(Args, Ar, TEXT("vislog.filter.record"),
					[](const FName Category, const bool bShouldRecord)
					{
						GetMutableDefault<UVisualLoggerUserSettings>()->SetCategoryShouldRecord(Category, bShouldRecord);
					});
			}));
#endif // UE_DEBUG_RECORDING_ENABLED

#if UE_DEBUG_RENDERING_ENABLED
	// Display-side commands route through UVisualLoggerUserSettings setters (default bSaveConfig=true) rather than the bare FVisualLogger statics.
	// The settings setters write the new value to DisplayCategoryStates (persisted to the user's EditorPerProjectUserSettings.ini)
	// AND mirror it into the FVisualLogger runtime registry, so a console-driven render-side change survives the next PostInitProperties hydration.
	// Going straight through FVisualLogger::SetCategoryShouldRender would touch only the runtime registry and the next editor restart would silently revert the change.
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdRender(
		TEXT("vislog.filter.render"),
		TEXT("Usage: vislog.filter.render <Category> <0|1>\nEnable or disable immediate rendering for a single VLog category. Persisted per-user to UVisualLoggerUserSettings::DisplayCategoryStates."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
			{
				SetCategoryBool(Args, Ar, TEXT("vislog.filter.render"),
					[](const FName Category, const bool bShouldRender)
					{
						GetMutableDefault<UVisualLoggerUserSettings>()->SetCategoryShouldRender(Category, bShouldRender);
					});
			}));
#endif // UE_DEBUG_RENDERING_ENABLED

#if UE_DEBUG_RECORDING_ENABLED
	// See CmdRecord: routes through UVisualLoggerUserSettings so the change persists as a per-user override.
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdRecordVerbosity(
		TEXT("vislog.filter.recordVerbosity"),
		TEXT("Usage: vislog.filter.recordVerbosity <Category> <Verbosity>\nSet the recording verbosity cap for a category."
		" Persisted per-user. Verbosity is one of NoLogging|Fatal|Error|Warning|Display|Log|Verbose|VeryVerbose|All, or a numeric 0..15."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
			{
				SetCategoryVerbosity(Args, Ar, TEXT("vislog.filter.recordVerbosity"),
					[](const FName Category, const ELogVerbosity::Type MaxVerbosity)
					{
						GetMutableDefault<UVisualLoggerUserSettings>()->SetCategoryRecordingVerbosity(Category, MaxVerbosity);
					});
			}));
#endif // UE_DEBUG_RECORDING_ENABLED

#if UE_DEBUG_RENDERING_ENABLED
	// See CmdRender: routes through UVisualLoggerUserSettings so the change persists.
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdRenderVerbosity(
		TEXT("vislog.filter.renderVerbosity"),
		TEXT("Usage: vislog.filter.renderVerbosity <Category> <Verbosity>\nSet the immediate-render verbosity cap for a category."
		" Persisted. See vislog.filter.recordVerbosity for accepted values."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
			{
				SetCategoryVerbosity(Args, Ar, TEXT("vislog.filter.renderVerbosity"),
					[](const FName Category, const ELogVerbosity::Type MaxVerbosity)
					{
						GetMutableDefault<UVisualLoggerUserSettings>()->SetCategoryRenderingVerbosity(Category, MaxVerbosity);
					});
			}));
#endif // UE_DEBUG_RENDERING_ENABLED

#if UE_DEBUG_RECORDING_ENABLED
	// See CmdRecord: routes through UVisualLoggerUserSettings so the change persists as a per-user override.
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdRecordLabels(
		TEXT("vislog.filter.recordLabels"),
		TEXT("Usage: vislog.filter.recordLabels <Category> <0|1>\nEnable or disable label allocation on the recording path for a single VLog category. Persisted per-user."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
			{
				SetCategoryBool(Args, Ar, TEXT("vislog.filter.recordLabels"),
					[](const FName Category, const bool bRecordLabel)
					{
						GetMutableDefault<UVisualLoggerUserSettings>()->SetCategoryShouldRecordLabel(Category, bRecordLabel);
					});
			}));

	// Reset commands: drop the user-side override and let the project default (UVisualLoggerSettings::DefaultRecordingStates) or DefaultWord apply.
	// Render-side does not need a counterpart because that map has no project-default tier - clearing a render row simply hides the category until the user re-touches it.
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdRecordReset(
		TEXT("vislog.filter.recordReset"),
		TEXT("Usage: vislog.filter.recordReset <Category>\nRemove the per-user recording override for a category."
		" The runtime registry reverts to the project default (UVisualLoggerSettings::DefaultRecordingStates) or to FCategoryFilterPackedState::DefaultWord if no project default exists."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
			{
				if (Args.Num() != 1)
				{
					Ar.Logf(ELogVerbosity::Warning, TEXT("Usage: vislog.filter.recordReset <Category>"));
					return;
				}
				const FName Category(*Args[0]);
				const bool bRemoved = GetMutableDefault<UVisualLoggerUserSettings>()->ResetCategoryRecordingOverride(Category);
				Ar.Logf(ELogVerbosity::Log, TEXT("vislog.filter.recordReset: %s%s"), *Args[0], bRemoved ? TEXT(" override removed") : TEXT(" had no override (no-op)"));
			}));

	static FAutoConsoleCommandWithOutputDevice CmdRecordResetAll(
		TEXT("vislog.filter.recordResetAll"),
		TEXT("Remove every per-user recording override at once. The runtime registry reverts to project defaults (or FCategoryFilterPackedState::DefaultWord where no project default exists) for the affected categories."),
		FConsoleCommandWithOutputDeviceDelegate::CreateLambda([](FOutputDevice& Ar)
			{
				GetMutableDefault<UVisualLoggerUserSettings>()->ResetAllCategoryRecordingOverrides();
				Ar.Logf(ELogVerbosity::Log, TEXT("vislog.filter.recordResetAll: all per-user recording overrides cleared."));
			}));
#endif // UE_DEBUG_RECORDING_ENABLED

#if UE_DEBUG_RENDERING_ENABLED
	// See CmdRender: routes through UVisualLoggerUserSettings so the change persists.
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdRenderLabels(
		TEXT("vislog.filter.renderLabels"),
		TEXT("Usage: vislog.filter.renderLabels <Category> <0|1>\nEnable or disable label allocation on the immediate-render path for a single VLog category. Persisted."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
			{
				SetCategoryBool(Args, Ar, TEXT("vislog.filter.renderLabels"),
					[](const FName Category, const bool bRenderLabel)
					{
						GetMutableDefault<UVisualLoggerUserSettings>()->SetCategoryShouldRenderLabel(Category, bRenderLabel);
					});
			}));
#endif // UE_DEBUG_RENDERING_ENABLED

	// Naming: the bulk *Verbosity commands only touch the verbosity-cap field, leaving ShouldRecord / ShouldRender bits alone.
	// They are named "...Verbosity" to mirror the per-category recordVerbosity / renderVerbosity commands and so users don't reach for them expecting a bulk enable/disable.
	// Use vislog.filter.setAllRecord / setAllRender (boolean variants below) for the enable/disable semantic.
#if UE_DEBUG_RECORDING_ENABLED
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdSetAllRecordVerbosity(
		TEXT("vislog.filter.setAllRecordVerbosity"),
		TEXT("Usage: vislog.filter.setAllRecordVerbosity <Verbosity>\nSet the recording verbosity cap on every currently-registered category."
		" Does not change the per-category record enable bit - use vislog.filter.setAllRecord for that."
		" Persisted per-user via UVisualLoggerUserSettings::RecordingCategoryStates."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
			{
				if (Args.Num() != 1)
				{
					Ar.Logf(ELogVerbosity::Warning, TEXT("Usage: vislog.filter.setAllRecordVerbosity <Verbosity>"));
					return;
				}
				const TOptional<ELogVerbosity::Type> Parsed = ParseVerbosity(Args[0]);
				if (!Parsed.IsSet())
				{
					Ar.Logf(ELogVerbosity::Warning, TEXT("vislog.filter.setAllRecordVerbosity: cannot parse '%s' as a verbosity."), *Args[0]);
					return;
				}
				// Single registry-wide write covering every category in one pass, then a single snapshot pass to persist the same value
				// into RecordingCategoryStates. Symmetric with vislog.filter.setAllRenderVerbosity: without the persistence pass the
				// next UVisualLoggerUserSettings::ApplySettings (PostInitProperties on the following editor start) would re-apply the
				// merged project default + unchanged user override on top of the freshly-defaulted runtime registry, silently reverting
				// the bulk change.
				FCategoryFilterPackedState NewState(0);
				NewState.SetRecordingMaxVerbosity(*Parsed);
				FVisualLogger::ApplyFilterToAllCategories(NewState.Word, static_cast<uint16>(EFilterField::RecordingMaxVerbosity));

				UVisualLoggerUserSettings* UserSettings = GetMutableDefault<UVisualLoggerUserSettings>();
				TArray<TPair<FName, uint32>> Snapshot;
				FVisualLogger::SnapshotCategoryFilters(Snapshot);
				for (const TPair<FName, uint32>& Row : Snapshot)
				{
					FVisualLoggerCategoryRecordingState& State = UserSettings->RecordingCategoryStates.FindOrAdd(Row.Key);
					State.SetRecordingMaxVerbosity(*Parsed);
				}
				UserSettings->SaveConfig();
				Ar.Logf(ELogVerbosity::Log, TEXT("vislog.filter.setAllRecordVerbosity: every category now caps recording verbosity at %s (persisted)"), ToString(*Parsed));
			}));
#endif // UE_DEBUG_RECORDING_ENABLED

#if UE_DEBUG_RENDERING_ENABLED
	// Render-side bulk verbosity set.
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdSetAllRenderVerbosity(
		TEXT("vislog.filter.setAllRenderVerbosity"),
		TEXT("Usage: vislog.filter.setAllRenderVerbosity <Verbosity>\nSet the immediate-render verbosity cap on every currently-registered category."
		" Persisted per-user via UVisualLoggerUserSettings::DisplayCategoryStates."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
			{
				if (Args.Num() != 1)
				{
					Ar.Logf(ELogVerbosity::Warning, TEXT("Usage: vislog.filter.setAllRenderVerbosity <Verbosity>"));
					return;
				}
				const TOptional<ELogVerbosity::Type> Parsed = ParseVerbosity(Args[0]);
				if (!Parsed.IsSet())
				{
					Ar.Logf(ELogVerbosity::Warning, TEXT("vislog.filter.setAllRenderVerbosity: cannot parse '%s' as a verbosity."), *Args[0]);
					return;
				}
				// Single registry-wide write covering every category in one pass (one read-lock acquire, N relaxed atomic CASes),
				// then a single iteration over the snapshot to persist the same value into DisplayCategoryStates.
				// The previous implementation called the per-row setter which re-entered ResolveOrRegisterFilter once per category
				// (N read-lock acquires plus potential write-lock upgrades on first-touches).
				FCategoryFilterPackedState NewState(0);
				NewState.SetRenderingMaxVerbosity(*Parsed);
				FVisualLogger::ApplyFilterToAllCategories(NewState.Word, static_cast<uint16>(EFilterField::RenderingMaxVerbosity));

				UVisualLoggerUserSettings* UserSettings = GetMutableDefault<UVisualLoggerUserSettings>();
				TArray<TPair<FName, uint32>> Snapshot;
				FVisualLogger::SnapshotCategoryFilters(Snapshot);
				for (const TPair<FName, uint32>& Row : Snapshot)
				{
					FVisualLoggerCategoryDisplayState& State = UserSettings->DisplayCategoryStates.FindOrAdd(Row.Key);
					State.SetRenderingMaxVerbosity(*Parsed);
				}
				UserSettings->SaveConfig();
				Ar.Logf(ELogVerbosity::Log, TEXT("vislog.filter.setAllRenderVerbosity: every category now caps rendering verbosity at %s (persisted)"), ToString(*Parsed));
			}));
#endif // UE_DEBUG_RENDERING_ENABLED

	// Bulk enable/disable commands.
	// The per-category record/render commands accept a 0|1 arg; these are their "all" counterparts.
	// Both sides persist: the render variant writes DisplayCategoryStates, the record variant writes RecordingCategoryStates,
	// then SaveConfig on UVisualLoggerUserSettings. Without the record-side persistence, the next ApplySettings call (PostInitProperties
	// at editor startup, or PostEditChangeProperty after a settings edit) would re-apply project defaults + the unchanged user map
	// over the freshly-defaulted runtime registry, silently reverting the bulk change.
#if UE_DEBUG_RECORDING_ENABLED
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdSetAllRecord(
		TEXT("vislog.filter.setAllRecord"),
		TEXT("Usage: vislog.filter.setAllRecord <0|1>\nEnable or disable recording on every currently-registered category."
		" Persisted per-user via UVisualLoggerUserSettings::RecordingCategoryStates."
		" Use vislog.filter.setAllRecordVerbosity to change the verbosity cap."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
			{
				if (Args.Num() != 1)
				{
					Ar.Logf(ELogVerbosity::Warning, TEXT("Usage: vislog.filter.setAllRecord <0|1>"));
					return;
				}
				const TOptional<bool> Parsed = ParseBool(Args[0]);
				if (!Parsed.IsSet())
				{
					Ar.Logf(ELogVerbosity::Warning, TEXT("vislog.filter.setAllRecord: cannot parse '%s' as a boolean."), *Args[0]);
					return;
				}
				// Bulk fast-path: see CmdSetAllRenderVerbosity above for the rationale (one registry-wide write, one snapshot pass to persist).
				FCategoryFilterPackedState NewState(0);
				NewState.SetShouldRecord(*Parsed);
				FVisualLogger::ApplyFilterToAllCategories(NewState.Word, static_cast<uint16>(EFilterField::ShouldRecord));

				UVisualLoggerUserSettings* UserSettings = GetMutableDefault<UVisualLoggerUserSettings>();
				TArray<TPair<FName, uint32>> Snapshot;
				FVisualLogger::SnapshotCategoryFilters(Snapshot);
				for (const TPair<FName, uint32>& Row : Snapshot)
				{
					FVisualLoggerCategoryRecordingState& State = UserSettings->RecordingCategoryStates.FindOrAdd(Row.Key);
					State.bShouldRecord = *Parsed;
				}
				UserSettings->SaveConfig();
				Ar.Logf(ELogVerbosity::Log, TEXT("vislog.filter.setAllRecord: every category recording = %s (persisted)"), *Parsed ? TEXT("true") : TEXT("false"));
			}));

	// Record-side label bulk enable/disable.
	// Independent of setAllRecord: the label bit controls whether the formatted description string is appended to the recorded FVisualLogEntry,
	// while ShouldRecord controls whether the entry is recorded at all. Use this when you want shapes recorded but their label strings suppressed (or vice versa).
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdSetAllRecordLabels(
		TEXT("vislog.filter.setAllRecordLabels"),
		TEXT("Usage: vislog.filter.setAllRecordLabels <0|1>\nEnable or disable label recording on every currently-registered category."
		" Persisted per-user via UVisualLoggerUserSettings::RecordingCategoryStates."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
			{
				if (Args.Num() != 1)
				{
					Ar.Logf(ELogVerbosity::Warning, TEXT("Usage: vislog.filter.setAllRecordLabels <0|1>"));
					return;
				}
				const TOptional<bool> Parsed = ParseBool(Args[0]);
				if (!Parsed.IsSet())
				{
					Ar.Logf(ELogVerbosity::Warning, TEXT("vislog.filter.setAllRecordLabels: cannot parse '%s' as a boolean."), *Args[0]);
					return;
				}
				FCategoryFilterPackedState NewState(0);
				NewState.SetShouldRecordLabel(*Parsed);
				FVisualLogger::ApplyFilterToAllCategories(NewState.Word, static_cast<uint16>(EFilterField::RecordLabel));

				UVisualLoggerUserSettings* UserSettings = GetMutableDefault<UVisualLoggerUserSettings>();
				TArray<TPair<FName, uint32>> Snapshot;
				FVisualLogger::SnapshotCategoryFilters(Snapshot);
				for (const TPair<FName, uint32>& Row : Snapshot)
				{
					FVisualLoggerCategoryRecordingState& State = UserSettings->RecordingCategoryStates.FindOrAdd(Row.Key);
					State.bRecordLabel = *Parsed;
				}
				UserSettings->SaveConfig();
				Ar.Logf(ELogVerbosity::Log, TEXT("vislog.filter.setAllRecordLabels: every category record-label = %s (persisted)"), *Parsed ? TEXT("true") : TEXT("false"));
			}));
#endif // UE_DEBUG_RECORDING_ENABLED

#if UE_DEBUG_RENDERING_ENABLED
	// Render-side bulk enable/disable.
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdSetAllRender(
		TEXT("vislog.filter.setAllRender"),
		TEXT("Usage: vislog.filter.setAllRender <0|1>\nEnable or disable immediate rendering on every currently-registered category."
		" Persisted per-user via UVisualLoggerUserSettings::DisplayCategoryStates."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
			{
				if (Args.Num() != 1)
				{
					Ar.Logf(ELogVerbosity::Warning, TEXT("Usage: vislog.filter.setAllRender <0|1>"));
					return;
				}
				const TOptional<bool> Parsed = ParseBool(Args[0]);
				if (!Parsed.IsSet())
				{
					Ar.Logf(ELogVerbosity::Warning, TEXT("vislog.filter.setAllRender: cannot parse '%s' as a boolean."), *Args[0]);
					return;
				}
				// Bulk fast-path: see CmdSetAllRenderVerbosity above.
				FCategoryFilterPackedState NewState(0);
				NewState.SetShouldRender(*Parsed);
				FVisualLogger::ApplyFilterToAllCategories(NewState.Word, static_cast<uint16>(EFilterField::ShouldRender));

				UVisualLoggerUserSettings* UserSettings = GetMutableDefault<UVisualLoggerUserSettings>();
				TArray<TPair<FName, uint32>> Snapshot;
				FVisualLogger::SnapshotCategoryFilters(Snapshot);
				for (const TPair<FName, uint32>& Row : Snapshot)
				{
					FVisualLoggerCategoryDisplayState& State = UserSettings->DisplayCategoryStates.FindOrAdd(Row.Key);
					State.bShouldRender = *Parsed;
				}
				UserSettings->SaveConfig();
				Ar.Logf(ELogVerbosity::Log, TEXT("vislog.filter.setAllRender: every category rendering = %s (persisted)"), *Parsed ? TEXT("true") : TEXT("false"));
			}));

	// Render-side label bulk enable/disable.
	// Independent of setAllRender: the label bit controls whether the formatted description string is dispatched to IVisualLoggerImmediateRenderSink::DrawLabel,
	// while ShouldRender controls whether the shape itself is dispatched. Use this when you want shapes visible but their labels suppressed (or vice versa).
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdSetAllRenderLabels(
		TEXT("vislog.filter.setAllRenderLabels"),
		TEXT("Usage: vislog.filter.setAllRenderLabels <0|1>\nEnable or disable the immediate-render label emission on every currently-registered category."
		" Persisted per-user via UVisualLoggerUserSettings::DisplayCategoryStates."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
			{
				if (Args.Num() != 1)
				{
					Ar.Logf(ELogVerbosity::Warning, TEXT("Usage: vislog.filter.setAllRenderLabels <0|1>"));
					return;
				}
				const TOptional<bool> Parsed = ParseBool(Args[0]);
				if (!Parsed.IsSet())
				{
					Ar.Logf(ELogVerbosity::Warning, TEXT("vislog.filter.setAllRenderLabels: cannot parse '%s' as a boolean."), *Args[0]);
					return;
				}
				FCategoryFilterPackedState NewState(0);
				NewState.SetShouldRenderLabel(*Parsed);
				FVisualLogger::ApplyFilterToAllCategories(NewState.Word, static_cast<uint16>(EFilterField::RenderLabel));

				UVisualLoggerUserSettings* UserSettings = GetMutableDefault<UVisualLoggerUserSettings>();
				TArray<TPair<FName, uint32>> Snapshot;
				FVisualLogger::SnapshotCategoryFilters(Snapshot);
				for (const TPair<FName, uint32>& Row : Snapshot)
				{
					FVisualLoggerCategoryDisplayState& State = UserSettings->DisplayCategoryStates.FindOrAdd(Row.Key);
					State.bRenderLabel = *Parsed;
				}
				UserSettings->SaveConfig();
				Ar.Logf(ELogVerbosity::Log, TEXT("vislog.filter.setAllRenderLabels: every category render-label = %s (persisted)"), *Parsed ? TEXT("true") : TEXT("false"));
			}));
#endif // UE_DEBUG_RENDERING_ENABLED

	// Reset clears the runtime registry always; additionally clears the per-user persisted state for both the render side (DisplayCategoryStates)
	// and the record-side per-user override (RecordingCategoryStates). The project-default map UVisualLoggerSettings::DefaultRecordingStates
	// is NOT cleared (clearing it would be a source-controlled file edit driven by a dev-console command - a P4 footgun).
	// Without clearing the user maps, the next UVisualLoggerUserSettings::PostInitProperties would re-hydrate the pre-reset state on top of the
	// freshly-defaulted runtime registry, silently undoing the reset on the next editor restart.
	static FAutoConsoleCommandWithOutputDevice CmdReset(
		TEXT("vislog.filter.reset"),
		TEXT("Reset every registered VLog category filter to its default state and clear the per-user persisted state in UVisualLoggerUserSettings (DisplayCategoryStates + RecordingCategoryStates)."
		" Project-wide UVisualLoggerSettings::DefaultRecordingStates is NOT modified; the runtime registry inherits those project defaults afterwards."),
		FConsoleCommandWithOutputDeviceDelegate::CreateLambda([](FOutputDevice& Ar)
			{
				FVisualLogger::ResetAllCategoryFiltersToDefault();
#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
				UVisualLoggerUserSettings* UserSettings = GetMutableDefault<UVisualLoggerUserSettings>();
				int32 ClearedDisplayEntries = 0;
				int32 ClearedRecordingEntries = 0;
	#if UE_DEBUG_RENDERING_ENABLED
				ClearedDisplayEntries = UserSettings->DisplayCategoryStates.Num();
				UserSettings->DisplayCategoryStates.Reset();
	#endif
	#if UE_DEBUG_RECORDING_ENABLED
				ClearedRecordingEntries = UserSettings->RecordingCategoryStates.Num();
				UserSettings->RecordingCategoryStates.Reset();
	#endif
				UserSettings->SaveConfig();
				// Re-apply so the project-default recording map (if any) re-seeds the runtime registry now that the user overrides are gone.
				UserSettings->ApplySettings();
				Ar.Logf(ELogVerbosity::Log, TEXT("vislog.filter.reset: runtime registry reset; cleared %d display-state entries and %d recording-override entries (project defaults preserved)."), ClearedDisplayEntries, ClearedRecordingEntries);
#else
				Ar.Logf(ELogVerbosity::Log, TEXT("vislog.filter.reset: runtime registry reset (user-side settings not compiled in)."));
#endif // UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
			}));

	// Dump the runtime filter registry. Accepts an optional category-name substring filter so users can grep for a specific entry without scrolling through the full registry.
	// Diagnostic-grade: useful for verifying that ApplySettings actually pushed the expected merged state to the registry after a settings edit.
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdDump(
		TEXT("vislog.filter.dump"),
		TEXT("Usage: vislog.filter.dump [CategorySubstring]\nDump every registered VLog category filter row (CategoryName + PackedState), or just the ones whose name contains the given substring. Output is sorted alphabetically by category name for stable diffing."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
			{
				TArray<TPair<FName, uint32>> Snapshot;
				FCategoryFilterRegistry::Get().Snapshot(Snapshot);
				// Sort alphabetically by category name so successive dumps diff cleanly.
				// The registry stores entries in first-touch order which varies run-to-run.
				Snapshot.Sort([](const TPair<FName, uint32>& Left, const TPair<FName, uint32>& Right)
					{
						return Left.Key.LexicalLess(Right.Key);
					});

				// Optional filter argument: case-insensitive substring match on the category name. Empty arg = match everything.
				const FString Filter = Args.Num() >= 1 ? Args[0] : FString();
				int32 MatchedCount = 0;
				for (const TPair<FName, uint32>& Row : Snapshot)
				{
					if (!Filter.IsEmpty() && !Row.Key.ToString().Contains(Filter, ESearchCase::IgnoreCase))
					{
						continue;
					}
					++MatchedCount;
					const FCategoryFilterPackedState State(Row.Value);
					Ar.Logf(ELogVerbosity::Log, TEXT("  %s: rec=%s(%s)%s ren=%s(%s)%s"),
						*Row.Key.ToString(),
						State.ShouldRecord() ? TEXT("on") : TEXT("off"),
						ToString(State.GetRecordingMaxVerbosity()),
						State.ShouldRecordLabel() ? TEXT(" label") : TEXT(""),
						State.ShouldRender() ? TEXT("on") : TEXT("off"),
						ToString(State.GetRenderingMaxVerbosity()),
						State.ShouldRenderLabel() ? TEXT(" label") : TEXT(""));
				}
				if (Filter.IsEmpty())
				{
					Ar.Logf(ELogVerbosity::Log, TEXT("vislog.filter.dump: %d categor%s registered"), Snapshot.Num(), Snapshot.Num() == 1 ? TEXT("y") : TEXT("ies"));
				}
				else
				{
					Ar.Logf(ELogVerbosity::Log, TEXT("vislog.filter.dump: %d / %d categor%s matched substring '%s'"), MatchedCount, Snapshot.Num(), MatchedCount == 1 ? TEXT("y") : TEXT("ies"), *Filter);
				}
			}));
AUTORTFM_DISABLE_END
} // namespace UE::VisualLogger::Filter::ConsoleCommands

#endif // UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
