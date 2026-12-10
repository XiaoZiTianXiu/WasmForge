// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "SlateDebuggerSubsystem.h"
#include "Editor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "NavLogQuery.h"
#include "NavLogSymbolication.h"
#include "NavLogCompactPath.h"
#include "ToolsetCore/ToolsetPermissionProvider.h"

#if WITH_SLATE_DEBUGGING
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#endif

#if WITH_SLATE_DEBUGGING
namespace UE::SlateDebugger::Private
{
	// A misspelled filter would otherwise match nothing and read as "no events happened".
	static bool ValidateFilters(const TCHAR* FunctionName, const FString& EventTypeFilter, const FString& FocusCauseFilter)
	{
		if (!NavLogQuery::IsValidEventType(EventTypeFilter))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("%s: Unknown EventTypeFilter '%s'. Use Input, AttemptNavigation, ExecuteNavigation, FocusChanging, FocusReceived, FocusLost, or empty for all."),
				FunctionName, *EventTypeFilter));
			return false;
		}
		if (!NavLogQuery::IsValidFocusCause(FocusCauseFilter))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("%s: Unknown FocusCauseFilter '%s'. Use Mouse, Navigation, SetDirectly, Cleared, OtherWidgetLostFocus, WindowActivate, or empty for all."),
				FunctionName, *FocusCauseFilter));
			return false;
		}
		return true;
	}

	// 0 or less would return the whole buffer, up to a million records, in one payload.
	static bool ValidateMaxCount(const TCHAR* FunctionName, int32 MaxCount)
	{
		if (MaxCount < 1)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: MaxCount must be at least 1, got %d."), FunctionName, MaxCount));
			return false;
		}
		return true;
	}
}
#else
namespace UE::SlateDebugger::Private
{
	static void RaiseSlateDebuggingCompiledOut(const TCHAR* FunctionName)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: Slate debugging is compiled out of this build (WITH_SLATE_DEBUGGING is 0)."), FunctionName));
	}
}
#endif

USlateDebuggerSubsystem* USlateDebuggerSubsystem::Get()
{
	return GEditor ? GEditor->GetEditorSubsystem<USlateDebuggerSubsystem>() : nullptr;
}

UObject* USlateDebuggerSubsystem::ResolveToolDispatchTarget() const
{
	return Get();
}

bool USlateDebuggerSubsystem::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}

void USlateDebuggerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
#if WITH_SLATE_DEBUGGING
	NavigationRecorder = MakeUnique<FSlateNavigationRecorder>();
#endif
}

void USlateDebuggerSubsystem::Deinitialize()
{
#if WITH_SLATE_DEBUGGING
	// Unsubscribe from FSlateDebugging before the recorder goes away.
	NavigationRecorder->Stop();
	NavigationRecorder.Reset();
#endif
	Super::Deinitialize();
}

#if WITH_SLATE_DEBUGGING
FSlateNavigationRecorder& USlateDebuggerSubsystem::GetNavigationRecorder() const
{
	return *NavigationRecorder;
}
#endif

void USlateDebuggerSubsystem::StartFocusRecording(bool bCaptureCallstack, bool bCaptureContext, int32 BufferSize)
{
#if WITH_SLATE_DEBUGGING
	if (BufferSize < FNavLogRecorderConfig::MinBufferSize || BufferSize > FNavLogRecorderConfig::MaxBufferSize)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("StartFocusRecording: BufferSize must be between %d and %d events, got %d."),
			FNavLogRecorderConfig::MinBufferSize, FNavLogRecorderConfig::MaxBufferSize, BufferSize));
		return;
	}

	FNavLogRecorderConfig Cfg;
	Cfg.bCaptureCallstack = bCaptureCallstack;
	Cfg.bCaptureContext = bCaptureContext;
	Cfg.BufferSize = BufferSize;
	NavigationRecorder->Start(Cfg);
	UE_LOGF(LogSlateNav, Log, "Focus recording started (buffer=%d)", BufferSize);
#else
	UE::SlateDebugger::Private::RaiseSlateDebuggingCompiledOut(TEXT("StartFocusRecording"));
#endif
}

void USlateDebuggerSubsystem::StopFocusRecording()
{
#if WITH_SLATE_DEBUGGING
	NavigationRecorder->Stop();
#else
	UE::SlateDebugger::Private::RaiseSlateDebuggingCompiledOut(TEXT("StopFocusRecording"));
#endif
}

void USlateDebuggerSubsystem::ClearFocusLog()
{
#if WITH_SLATE_DEBUGGING
	NavigationRecorder->Clear();
#else
	UE::SlateDebugger::Private::RaiseSlateDebuggingCompiledOut(TEXT("ClearFocusLog"));
#endif
}

FNavLogStatus USlateDebuggerSubsystem::GetFocusLogStatus() const
{
#if WITH_SLATE_DEBUGGING
	return NavigationRecorder->GetStatus();
#else
	UE::SlateDebugger::Private::RaiseSlateDebuggingCompiledOut(TEXT("GetFocusLogStatus"));
	return FNavLogStatus{};
#endif
}

TArray<FNavLogRecord> USlateDebuggerSubsystem::GetFocusEvents(const FString& WidgetNameFilter, const FString& EventTypeFilter, const FString& FocusCauseFilter, int32 UserIndex, int32 MaxCount, bool bIncludePath) const
{
#if WITH_SLATE_DEBUGGING
	if (!UE::SlateDebugger::Private::ValidateMaxCount(TEXT("GetFocusEvents"), MaxCount)
		|| !UE::SlateDebugger::Private::ValidateFilters(TEXT("GetFocusEvents"), EventTypeFilter, FocusCauseFilter))
	{
		return {};
	}
	TArray<FNavLogRecord> All;
	NavigationRecorder->GetRecordsNewestFirst(All);
	TArray<FNavLogRecord> Filtered = NavLogQuery::FilterEvents(All, WidgetNameFilter, EventTypeFilter, FocusCauseFilter, UserIndex, MaxCount);
	for (FNavLogRecord& R : Filtered)
	{
		if (bIncludePath)
		{
			// Lean surface: compact the path to named/Blueprint nodes. No callstack here (that's
			// a GetFocusEventDetail/ReconstructFocusPath deep-dive).
			TArray<FNavLogWidgetRef> Compact;
			NavLogCompactPath::BuildCompactPath(R.NewWidgetPath, Compact);
			R.NewWidgetPath = MoveTemp(Compact);
		}
		else
		{
			// Path omitted for cheap bulk browsing; leaf refs + cause + context remain.
			R.NewWidgetPath.Reset();
		}
	}
	return Filtered;
#else
	UE::SlateDebugger::Private::RaiseSlateDebuggingCompiledOut(TEXT("GetFocusEvents"));
	return {};
#endif
}

FFocusPathResult USlateDebuggerSubsystem::ReconstructFocusPath(const FString& WidgetName, int32 OccurrenceFromEnd) const
{
#if WITH_SLATE_DEBUGGING
	TArray<FNavLogRecord> All;
	NavigationRecorder->GetRecordsNewestFirst(All);
	FFocusPathResult R = NavLogQuery::ReconstructPath(All, WidgetName, OccurrenceFromEnd);
	if (R.bFound)
	{
		// At this point R.FocusRecord.Callstack is still empty; the raw return addresses live in the
		// non-reflected FocusRecord.CallstackAddrs. Symbolicate to populate FocusRecord.Callstack
		// (function names), then copy those names up to the top-level Callstack the caller reads.
		NavLogSymbolication::SymbolicateInPlace(R.FocusRecord);
		R.Callstack = R.FocusRecord.Callstack;
	}
	else
	{
		R.Summary = FString::Printf(TEXT("No FocusReceived recorded for widget matching '%s'."), *WidgetName);
	}
	return R;
#else
	UE::SlateDebugger::Private::RaiseSlateDebuggingCompiledOut(TEXT("ReconstructFocusPath"));
	return FFocusPathResult{};
#endif
}

FNavLogRecord USlateDebuggerSubsystem::GetCurrentFocus(int32 UserIndex) const
{
	FNavLogRecord R;
	R.EventType = ENavLogEventType::FocusReceived;
#if WITH_SLATE_DEBUGGING
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication& App = FSlateApplication::Get();
		const int32 User = (UserIndex < 0) ? App.GetUserIndexForKeyboard() : UserIndex;
		R.UserIndex = User;
		if (TSharedPtr<SWidget> Focused = App.GetUserFocusedWidget(User))
		{
			R.NewWidget = NavLogTypes::MakeWidgetRef(Focused.Get());
			FWidgetPath Path;
			if (App.FindPathToWidget(Focused.ToSharedRef(), Path))
			{
				TArray<FNavLogWidgetRef> FullPath;
				NavLogTypes::BuildPathFromWidgetPath(Path, FullPath);
				NavLogCompactPath::BuildCompactPath(FullPath, R.NewWidgetPath);
			}
		}
	}
#else
	UE::SlateDebugger::Private::RaiseSlateDebuggingCompiledOut(TEXT("GetCurrentFocus"));
#endif
	return R;
}

TArray<FNavLogTimelineEntry> USlateDebuggerSubsystem::GetFocusTimeline(int32 MaxCount, const FString& EventTypeFilter, const FString& FocusCauseFilter, int32 UserIndex) const
{
#if WITH_SLATE_DEBUGGING
	if (!UE::SlateDebugger::Private::ValidateMaxCount(TEXT("GetFocusTimeline"), MaxCount)
		|| !UE::SlateDebugger::Private::ValidateFilters(TEXT("GetFocusTimeline"), EventTypeFilter, FocusCauseFilter))
	{
		return {};
	}
	TArray<FNavLogRecord> All;
	NavigationRecorder->GetRecordsNewestFirst(All);
	return NavLogQuery::BuildTimeline(All, EventTypeFilter, FocusCauseFilter, UserIndex, MaxCount);
#else
	UE::SlateDebugger::Private::RaiseSlateDebuggingCompiledOut(TEXT("GetFocusTimeline"));
	return {};
#endif
}

FFocusPathResult USlateDebuggerSubsystem::GetFocusEventDetail(int64 Seq) const
{
#if WITH_SLATE_DEBUGGING
	TArray<FNavLogRecord> All;
	NavigationRecorder->GetRecordsNewestFirst(All);
	FFocusPathResult R = NavLogQuery::ReconstructBySeq(All, Seq);
	if (R.bFound)
	{
		// Deep-dive: symbolicate the focus record's callstack and surface it at the top level
		// (identical treatment to ReconstructFocusPath).
		NavLogSymbolication::SymbolicateInPlace(R.FocusRecord);
		R.Callstack = R.FocusRecord.Callstack;
	}
	else
	{
		R.Summary = FString::Printf(TEXT("No recorded event with seq %lld (evicted or never recorded)."), Seq);
	}
	return R;
#else
	UE::SlateDebugger::Private::RaiseSlateDebuggingCompiledOut(TEXT("GetFocusEventDetail"));
	return FFocusPathResult{};
#endif
}
