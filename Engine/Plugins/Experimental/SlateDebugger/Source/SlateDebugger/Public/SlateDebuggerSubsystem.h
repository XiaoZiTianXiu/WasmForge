// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "EditorSubsystem.h"
#include "Logging/LogMacros.h"
#include "NavLogTypes.h"
#include "SlateNavigationRecorder.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "SlateDebuggerSubsystem.generated.h"

#define UE_API SLATEDEBUGGER_API

UE_API DECLARE_LOG_CATEGORY_EXTERN(LogSlateNav, Log, All);

/**
 * Debugs Slate at runtime. The navigation section records focus changes, navigation attempts
 * (with the hit-test candidates considered) and the input that caused them, so an agent can
 * explain why a widget received focus. Registered focus-context providers (CommonUI, for one)
 * add framework state to each focus record. The same recording can be opened in the Navigation
 * Logger editor tab. Load this when investigating focus or gamepad/keyboard navigation in PIE
 * or in editor UI. Widget lifetime debugging (constructed, destructed, rebuilt) lives in
 * UMGDebuggerSubsystem.
 */
UCLASS(MinimalAPI)
class USlateDebuggerSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	/** The editor subsystem, or null when there is no editor. */
	static UE_API USlateDebuggerSubsystem* Get();

#if WITH_SLATE_DEBUGGING
	/** The recording behind the navigation tools. The Navigation Logger tab reads it directly. */
	UE_API FSlateNavigationRecorder& GetNavigationRecorder() const;
#endif

	// ---- Navigation ----

	/**
	 * Starts recording Slate focus and navigation events into an in-memory buffer, discarding
	 * events already captured.
	 *
	 * @param bCaptureCallstack Capture a C++ callstack on each FocusReceived (heavier).
	 * @param bCaptureContext   Ask the registered focus-context providers (CommonUI, for one) to add context to each FocusReceived.
	 * @param BufferSize        Number of events retained before the oldest are dropped, 64 to 1048576.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Slate|Navigation")
	UE_API void StartFocusRecording(bool bCaptureCallstack = true, bool bCaptureContext = true, int32 BufferSize = 16384);

	/** Stops recording. The buffer is retained for querying. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Slate|Navigation")
	UE_API void StopFocusRecording();

	/** Clears all recorded events. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Slate|Navigation")
	UE_API void ClearFocusLog();

	/** Recording status: on/off, record count, dropped count, time span. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Slate|Navigation")
	UE_API FNavLogStatus GetFocusLogStatus() const;

	/**
	 * Recent events (newest first), filtered.
	 *
	 * @param WidgetNameFilter Case-insensitive substring matched against any widget in a record. Empty = all.
	 * @param EventTypeFilter  One of Input/AttemptNavigation/ExecuteNavigation/FocusChanging/FocusReceived/FocusLost. Empty = all.
	 * @param FocusCauseFilter One of Mouse/Navigation/SetDirectly/Cleared/OtherWidgetLostFocus/WindowActivate. Empty = all; excludes non-focus records when set.
	 * @param UserIndex        -1 = all users.
	 * @param MaxCount         Maximum records to return, at least 1. Smaller values are rejected.
	 * @param bIncludePath     false = omit the widget path (leaf + cause + context only) for cheap bulk browsing.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Slate|Navigation")
	UE_API TArray<FNavLogRecord> GetFocusEvents(const FString& WidgetNameFilter, const FString& EventTypeFilter, const FString& FocusCauseFilter = TEXT(""), int32 UserIndex = -1, int32 MaxCount = 50, bool bIncludePath = true) const;

	/**
	 * Reconstructs the causal chain (input -> navigation -> focus + context + callstack) that gave a widget focus.
	 *
	 * @param WidgetName        Case-insensitive substring identifying the widget that received focus.
	 * @param OccurrenceFromEnd 0 = most recent time it received focus, 1 = the time before, etc.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Slate|Navigation")
	UE_API FFocusPathResult ReconstructFocusPath(const FString& WidgetName, int32 OccurrenceFromEnd = 0) const;

	/**
	 * What has focus RIGHT NOW for a user, queried live from Slate, with its full widget path.
	 *
	 * @param UserIndex -1 = the keyboard user.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Slate|Navigation")
	UE_API FNavLogRecord GetCurrentFocus(int32 UserIndex = -1) const;

	/**
	 * Lightweight chronological digest of recorded events (oldest->newest). No paths/callstack.
	 *
	 * @param MaxCount         Maximum entries (most recent), returned oldest-first, at least 1. Smaller values are rejected.
	 * @param EventTypeFilter  One of Input/AttemptNavigation/ExecuteNavigation/FocusChanging/FocusReceived/FocusLost. Empty = all.
	 * @param FocusCauseFilter One of Mouse/Navigation/SetDirectly/Cleared/OtherWidgetLostFocus/WindowActivate. Empty = all; excludes non-focus records when set.
	 * @param UserIndex        -1 = all users.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Slate|Navigation")
	UE_API TArray<FNavLogTimelineEntry> GetFocusTimeline(int32 MaxCount = 200, const FString& EventTypeFilter = TEXT(""), const FString& FocusCauseFilter = TEXT(""), int32 UserIndex = -1) const;

	/**
	 * The full causal chain for ONE event, located precisely by its sequence number (from any
	 * GetFocusEvents/GetFocusTimeline row). FocusReceived -> full path + symbolicated callstack +
	 * context + linked input/nav; other event types -> that record bare. bFound=false if evicted.
	 *
	 * @param Seq The record's sequence number.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Slate|Navigation")
	UE_API FFocusPathResult GetFocusEventDetail(int64 Seq) const;

	//~ Begin USubsystem
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;
	//~ End USubsystem

	//~ Begin IToolsetProvider
	virtual bool UsesInstanceDispatch() const override { return true; }
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;
	UE_API virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End IToolsetProvider

private:
#if WITH_SLATE_DEBUGGING
	TUniquePtr<FSlateNavigationRecorder> NavigationRecorder;
#endif
};

#undef UE_API
