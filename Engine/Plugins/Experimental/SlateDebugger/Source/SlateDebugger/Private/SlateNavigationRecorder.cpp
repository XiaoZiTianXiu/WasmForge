// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "SlateNavigationRecorder.h"
#if WITH_SLATE_DEBUGGING
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "GenericPlatform/GenericPlatformStackWalk.h"
#include "HAL/PlatformStackWalk.h"
#include "HAL/IConsoleManager.h"
#include "Features/IModularFeatures.h"
#include "Types/SlateEnums.h"
#include "Input/NavigationReply.h"
#include "NavLogLine.h"
#include "SlateDebuggerFocusContextProvider.h"
#include "SlateDebuggerSubsystem.h" // LogSlateNav category
#include "Widgets/SWidget.h"

static TAutoConsoleVariable<int32> CVarSlateNavCaptureCallstack(
	TEXT("SlateNav.CaptureCallstack"),
	1,
	TEXT("1 = capture a callstack (raw addresses, symbolicated lazily on query) on each FocusReceived. ")
	TEXT("0 = skip capture entirely. StartFocusRecording(bCaptureCallstack) sets this on start; ")
	TEXT("it can be toggled live from the console."),
	ECVF_Default);

static FString FocusCauseToString(EFocusCause Cause)
{
	switch (Cause)
	{
	case EFocusCause::Mouse: return TEXT("Mouse");
	case EFocusCause::Navigation: return TEXT("Navigation");
	case EFocusCause::SetDirectly: return TEXT("SetDirectly");
	case EFocusCause::Cleared: return TEXT("Cleared");
	case EFocusCause::OtherWidgetLostFocus: return TEXT("OtherWidgetLostFocus");
	case EFocusCause::WindowActivate: return TEXT("WindowActivate");
	default: return TEXT("Unknown");
	}
}

void FSlateNavigationRecorder::Start(const FNavLogRecorderConfig& InConfig)
{
	check(IsInGameThread());
	Stop();
	Config = InConfig;
	// The CVAR is the single source of truth for capture; seed it from the requested config.
	// Use SetWithCurrentPriority so Start() overrides a prior console set too: a plain
	// Set(..., ECVF_SetByCode) would be rejected by CanChange if the CVAR was last set from
	// the console (higher priority), silently dropping the StartFocusRecording argument.
	CVarSlateNavCaptureCallstack->SetWithCurrentPriority(InConfig.bCaptureCallstack ? 1 : 0);
	Buffer.Init(Config.BufferSize);
	NextSeq = 0;
	FSlateDebugging::FocusEvent.AddRaw(this, &FSlateNavigationRecorder::OnFocusEvent);
	FSlateDebugging::AttemptNavigationEvent.AddRaw(this, &FSlateNavigationRecorder::OnAttemptNavigation);
	// NOTE: We intentionally do NOT subscribe to FSlateDebugging::ExecuteNavigationEvent.
	// Its payload (FSlateDebuggingExecuteNavigationEventArgs) is empty and carries no user
	// index to correlate against, so there is nothing to record. ExecuteNavigation's effect
	// is already captured as the subsequent FocusReceived event with EFocusCause::Navigation.
	if (Config.bCaptureNavCandidates)
	{
		FHittestGrid::OnFindNextFocusableWidgetExecuted.AddRaw(this, &FSlateNavigationRecorder::OnFindNextFocusableWidget);
	}
	FSlateDebugging::RegisterWidgetInputRoutingEvent(this);
	bRecording = true;
}

void FSlateNavigationRecorder::Stop()
{
	check(IsInGameThread());
	if (bRecording)
	{
		FSlateDebugging::FocusEvent.RemoveAll(this);
		FSlateDebugging::AttemptNavigationEvent.RemoveAll(this);
		FHittestGrid::OnFindNextFocusableWidgetExecuted.RemoveAll(this);
		FSlateDebugging::UnregisterWidgetInputRoutingEvent(this);
		bRecording = false;
	}
}

void FSlateNavigationRecorder::Clear()
{
	check(IsInGameThread());
	Buffer.Clear();
	NextSeq = 0;
}

FNavLogStatus FSlateNavigationRecorder::GetStatus() const
{
	FNavLogStatus S;
	S.bRecording = bRecording;
	S.RecordCount = Buffer.Num();
	S.DroppedCount = Buffer.GetDroppedCount();
	TArray<FNavLogRecord> All;
	Buffer.GetAllOldestFirst(All);
	if (All.Num() > 0) { S.FirstTimeSeconds = All[0].TimeSeconds; S.LastTimeSeconds = All.Last().TimeSeconds; }
	return S;
}

void FSlateNavigationRecorder::GetRecordsNewestFirst(TArray<FNavLogRecord>& Out) const
{
	Buffer.GetAllNewestFirst(Out);
}

bool FSlateNavigationRecorder::TryGetRecordBySeq(int64 Seq, FNavLogRecord& Out) const
{
	TArray<FNavLogRecord> All;
	Buffer.GetAllNewestFirst(All);
	for (const FNavLogRecord& R : All)
	{
		if (R.Seq == Seq) { Out = R; return true; }
	}
	return false;
}

bool FSlateNavigationRecorder::IsInsideOwnWindow(const SWidget* W) const
{
	TSharedPtr<const SWidget> Root = OwnWindowRoot.Pin();
	if (!Root.IsValid() || W == nullptr)
	{
		return false;
	}
	for (const SWidget* Cur = W; Cur != nullptr; Cur = Cur->GetParentWidget().Get())
	{
		if (Cur == Root.Get())
		{
			return true;
		}
	}
	return false;
}

FNavLogRecord FSlateNavigationRecorder::BeginRecord(ENavLogEventType Type, int32 UserIndex)
{
	FNavLogRecord R;
	R.Seq = NextSeq++;
	R.FrameCounter = (int64)GFrameCounter;
	R.TimeSeconds = FPlatformTime::Seconds();
	R.UserIndex = UserIndex;
	R.EventType = Type;
	return R;
}

void FSlateNavigationRecorder::OnFocusEvent(const FSlateDebuggingFocusEventArgs& Args)
{
	check(IsInGameThread());

	// Drop any focus event that touches our own window. Checking both endpoints is required: on a
	// FocusLost (and the losing side of FocusChanging) the own-window widget is the OLD one, so
	// filtering only NewFocusedWidget would leak our tab's own FocusLost when focus leaves the tab.
	if (Config.bIgnoreOwnEvents
		&& (IsInsideOwnWindow(Args.NewFocusedWidget.Get()) || IsInsideOwnWindow(Args.OldFocusedWidget.Get())))
	{
		return;
	}

	ENavLogEventType Type = ENavLogEventType::FocusChanging;
	switch (Args.FocusEventType)
	{
	case ESlateDebuggingFocusEvent::FocusChanging: Type = ENavLogEventType::FocusChanging; break;
	case ESlateDebuggingFocusEvent::FocusLost:     Type = ENavLogEventType::FocusLost; break;
	case ESlateDebuggingFocusEvent::FocusReceived: Type = ENavLogEventType::FocusReceived; break;
	default: break;
	}

	FNavLogRecord R = BeginRecord(Type, Args.FocusEvent.GetUser());
	R.FocusCause = FocusCauseToString(Args.FocusEvent.GetCause());
	R.OldWidget = NavLogTypes::MakeWidgetRef(Args.OldFocusedWidget.Get());
	R.NewWidget = NavLogTypes::MakeWidgetRef(Args.NewFocusedWidget.Get());
	NavLogTypes::BuildPathFromWidgetPath(Args.NewFocusedWidgetPath, R.NewWidgetPath);

	if (Type == ENavLogEventType::FocusReceived)
	{
		if (CVarSlateNavCaptureCallstack.GetValueOnGameThread() != 0)
		{
			// Cheap: unwind only (raw return addresses). Symbolication happens lazily at
			// query time, for the few records actually inspected.
			uint64 Addrs[24] = {0};
			const uint32 Depth = FPlatformStackWalk::CaptureStackBackTrace(Addrs, 24);
			R.CallstackAddrs.Reserve(Depth);
			for (uint32 i = 0; i < Depth; ++i)
			{
				if (Addrs[i] != 0) { R.CallstackAddrs.Add(Addrs[i]); }
			}
		}
		if (Config.bCaptureContext)
		{
			IModularFeatures::FScopedLockModularFeatureList ScopedLock;
			for (const ISlateDebuggerFocusContextProvider* Provider : IModularFeatures::Get().GetModularFeatureImplementations<ISlateDebuggerFocusContextProvider>(ISlateDebuggerFocusContextProvider::GetModularFeatureName()))
			{
				Provider->GatherFocusContext(Args.FocusEvent.GetUser(), R.Context);
			}
		}
	}

	UE_LOGF(LogSlateNav, Verbose, "%ls", *NavLogLine::FormatLogLine(R));
	Buffer.Add(MoveTemp(R));
}

static FString EnumToDisplay(const UEnum* E, int64 Value)
{
	return E ? E->GetNameStringByValue(Value) : FString::Printf(TEXT("%lld"), Value);
}

// High-frequency pointer-motion / preview input events are not focus-relevant and, if
// recorded, flood the ring buffer and evict the focus/navigation records we actually want.
// Mirror FConsoleSlateDebugger's default-disabled set: skip these at capture time.
static bool ShouldRecordInputEvent(ESlateDebuggingInputEvent Type)
{
	switch (Type)
	{
	case ESlateDebuggingInputEvent::MouseMove:
	case ESlateDebuggingInputEvent::MouseEnter:
	case ESlateDebuggingInputEvent::MouseLeave:
	case ESlateDebuggingInputEvent::PreviewMouseButtonDown:
	case ESlateDebuggingInputEvent::TouchForceChanged:
	case ESlateDebuggingInputEvent::TouchFirstMove:
	case ESlateDebuggingInputEvent::TouchMoved:
	case ESlateDebuggingInputEvent::PreviewKeyDown:
	case ESlateDebuggingInputEvent::AnalogInput:
	case ESlateDebuggingInputEvent::MotionDetected:
		return false;
	default:
		return true;
	}
}

void FSlateNavigationRecorder::OnAttemptNavigation(const FSlateDebuggingNavigationEventArgs& Args)
{
	check(IsInGameThread());
	if (Config.bIgnoreOwnEvents && Args.NavigationSource.IsValid()
		&& IsInsideOwnWindow(&Args.NavigationSource.GetLastWidget().Get()))
	{
		// Skipping an own-window nav: clear any candidates the hit-test delegate captured for
		// it this frame so they can't stale-attach to a later, coincidentally-matching nav.
		PendingCandidates = FPendingCandidates{};
		return;
	}
	FNavLogRecord R = BeginRecord(ENavLogEventType::AttemptNavigation, Args.NavigationEvent.GetUserIndex());
	R.NavDirection = EnumToDisplay(StaticEnum<EUINavigation>(), (int64)Args.NavigationEvent.GetNavigationType());
	R.NavGenesis   = EnumToDisplay(StaticEnum<ENavigationGenesis>(), (int64)Args.NavigationEvent.GetNavigationGenesis());
	R.NavMethod    = EnumToDisplay(StaticEnum<ESlateDebuggingNavigationMethod>(), (int64)Args.NavigationMethod);
	if (Args.NavigationSource.IsValid())
	{
		R.SourceWidget = NavLogTypes::MakeWidgetRef(&Args.NavigationSource.GetLastWidget().Get());
	}
	R.DestinationWidget = NavLogTypes::MakeWidgetRef(Args.DestinationWidget.Get());
	if (PendingCandidates.bValid
		&& PendingCandidates.UserIndex == R.UserIndex
		&& PendingCandidates.Direction == Args.NavigationEvent.GetNavigationType())
	{
		R.NavCandidates = MoveTemp(PendingCandidates.Candidates);
	}
	PendingCandidates = FPendingCandidates{};   // reset either way so stale candidates never leak
	UE_LOGF(LogSlateNav, Verbose, "%ls", *NavLogLine::FormatLogLine(R));
	Buffer.Add(MoveTemp(R));
}

void FSlateNavigationRecorder::OnFindNextFocusableWidget(const FHittestGrid* /*Grid*/,
	const FHittestGrid::FDebuggingFindNextFocusableWidgetArgs& Args)
{
	check(IsInGameThread());
	TArray<TPair<const SWidget*, FString>> Considered;
	Considered.Reserve(Args.IntermediateResults.Num());
	for (const FHittestGrid::FDebuggingFindNextFocusableWidgetArgs::FWidgetResult& WR : Args.IntermediateResults)
	{
		Considered.Emplace(WR.Widget.Get(), WR.Result.ToString());
	}
	PendingCandidates.Direction = Args.Direction;
	PendingCandidates.UserIndex = Args.UserIndex;
	PendingCandidates.Candidates = NavLogTypes::BuildNavCandidates(Considered, Args.Result.Get());
	PendingCandidates.bValid = true;
}

void FSlateNavigationRecorder::OnInputEvent(ESlateDebuggingInputEvent InputEventType,
	const FReply& /*InReply*/, const TSharedPtr<SWidget>& HandlerWidget)
{
	check(IsInGameThread());
	if (!ShouldRecordInputEvent(InputEventType))
	{
		// Skip noisy pointer-motion events so they don't evict focus/navigation records.
		return;
	}
	if (Config.bIgnoreOwnEvents && IsInsideOwnWindow(HandlerWidget.Get()))
	{
		return;
	}
	FNavLogRecord R = BeginRecord(ENavLogEventType::Input, PendingInputUser);
	R.InputEventName = EnumToDisplay(StaticEnum<ESlateDebuggingInputEvent>(), (int64)InputEventType);
	R.KeyName = PendingKeyName;
	R.HandlerWidget = NavLogTypes::MakeWidgetRef(HandlerWidget.Get());
	UE_LOGF(LogSlateNav, Verbose, "%ls", *NavLogLine::FormatLogLine(R));
	Buffer.Add(MoveTemp(R));
}

void FSlateNavigationRecorder::OnProcessInput(ESlateDebuggingInputEvent Type, const FInputEvent& Event)
{
	PendingInputUser = Event.GetUserIndex();

	// Capture the initiating key name for key events so OnInputEvent (and later
	// ReconstructFocusPath) can report which key drove the input.
	// NOTE: KeyChar is intentionally excluded. A KeyChar event is delivered as an
	// FCharacterEvent, NOT an FKeyEvent, so static_cast<const FKeyEvent&> on it is undefined
	// behaviour and crashes when the bogus FKey's cached TSharedPtr<FKeyDetails> is released.
	// The preceding KeyDown/KeyUp already captured the key name for correlation.
	switch (Type)
	{
	case ESlateDebuggingInputEvent::PreviewKeyDown:
	case ESlateDebuggingInputEvent::KeyDown:
	case ESlateDebuggingInputEvent::KeyUp:
		PendingKeyName = static_cast<const FKeyEvent&>(Event).GetKey().GetFName();
		break;
	default:
		PendingKeyName = NAME_None;
		break;
	}
}
#endif // WITH_SLATE_DEBUGGING
