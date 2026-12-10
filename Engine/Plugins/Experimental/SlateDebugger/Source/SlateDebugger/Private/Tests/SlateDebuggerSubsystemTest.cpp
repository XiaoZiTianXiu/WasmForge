// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/ScriptExceptionCapture.h"
#include "Misc/AutomationTest.h"
#include "NavLogTypes.h"
#include "SlateDebuggerSubsystem.h"
#include "SlateDebuggerTestPermissionProvider.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_SLATE_DEBUGGING
#include "Debugging/SlateDebugging.h"
#include "Features/IModularFeatures.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/Events.h"
#include "Input/HittestGrid.h"
#include "Input/NavigationReply.h"
#include "InputCoreTypes.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/ArrangedWidget.h"
#include "Layout/WidgetPath.h"
#include "SlateDebuggerFocusContextProvider.h"
#include "SlateNavigationRecorder.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#endif

#if WITH_SLATE_DEBUGGING
namespace UE::SlateDebugger::Tests
{
	const TCHAR* const TestContextSource = TEXT("SlateDebuggerTest");

	class FTestFocusContextProvider final : public ISlateDebuggerFocusContextProvider
	{
	public:
		virtual void GatherFocusContext(int32 UserIndex, TArray<FNavLogContextEntry>& OutContext) const override
		{
			FNavLogContextEntry& Entry = OutContext.AddDefaulted_GetRef();
			Entry.Source = TestContextSource;
			Entry.Key = TEXT("UserIndex");
			Entry.Value = FString::FromInt(UserIndex);
		}
	};
}
#endif

BEGIN_DEFINE_SPEC(
	FSlateDebuggerSubsystemTest,
	"Editor.SlateDebugger.Navigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::CriticalPriority)

#if WITH_SLATE_DEBUGGING
UE::SlateDebugger::Tests::FTestFocusContextProvider ContextProvider;

/** Arranged path with empty geometry; the recorder only reads which widgets are on it. */
FWidgetPath MakeWidgetPath(const TArray<TSharedRef<SWidget>>& RootToLeaf);

/**
 * Stand ins for FSlateApplication's own broadcasts. Reaching them for real needs a visible window and
 * platform input; broadcasting here exercises everything the recorder owns, which is the bindings and handlers.
 */
void SimulateFocusReceived(const TSharedRef<SWidget>& Widget, EFocusCause Cause = EFocusCause::SetDirectly, int32 UserIndex = 0);
void SimulateNavigation(const TSharedRef<SWidget>& Source, const TSharedRef<SWidget>& Destination, EUINavigation Direction, int32 UserIndex = 0);
void SimulateKeyDown(const FKey& Key, const TSharedRef<SWidget>& Handler, int32 UserIndex = 0);

bool HasTestContext(const TArray<FNavLogContextEntry>& Context) const;
#endif

END_DEFINE_SPEC(FSlateDebuggerSubsystemTest)

#if WITH_SLATE_DEBUGGING
FWidgetPath FSlateDebuggerSubsystemTest::MakeWidgetPath(const TArray<TSharedRef<SWidget>>& RootToLeaf)
{
	FArrangedChildren Arranged(EVisibility::All);
	for (const TSharedRef<SWidget>& Widget : RootToLeaf)
	{
		Arranged.AddWidget(FArrangedWidget(Widget, FGeometry()));
	}
	return FWidgetPath(nullptr, Arranged);
}

void FSlateDebuggerSubsystemTest::SimulateFocusReceived(const TSharedRef<SWidget>& Widget, EFocusCause Cause, int32 UserIndex)
{
	FSlateDebugging::BroadcastFocusReceived(FFocusEvent(Cause, static_cast<uint32>(UserIndex)), FWeakWidgetPath(), nullptr, MakeWidgetPath({ Widget }), Widget);
}

void FSlateDebuggerSubsystemTest::SimulateNavigation(const TSharedRef<SWidget>& Source, const TSharedRef<SWidget>& Destination, EUINavigation Direction, int32 UserIndex)
{
	const FNavigationEvent NavigationEvent(FModifierKeysState(), UserIndex, Direction, ENavigationGenesis::Keyboard);
	FSlateDebugging::BroadcastAttemptNavigation(NavigationEvent, FNavigationReply::Explicit(Destination), MakeWidgetPath({ Source }), Destination, ESlateDebuggingNavigationMethod::Explicit);
}

void FSlateDebuggerSubsystemTest::SimulateKeyDown(const FKey& Key, const TSharedRef<SWidget>& Handler, int32 UserIndex)
{
	const FKeyEvent KeyEvent(Key, FModifierKeysState(), static_cast<uint32>(UserIndex), /*bIsRepeat*/ false, /*CharacterCode*/ 0, /*KeyCode*/ 0);
	FSlateDebugging::FScopeProcessInputEvent ProcessScope(ESlateDebuggingInputEvent::KeyDown, KeyEvent);
	FSlateDebugging::BroadcastInputEvent(ESlateDebuggingInputEvent::KeyDown, &KeyEvent, FReply::Handled(), Handler);
}

bool FSlateDebuggerSubsystemTest::HasTestContext(const TArray<FNavLogContextEntry>& Context) const
{
	return Context.ContainsByPredicate([](const FNavLogContextEntry& Entry)
	{
		return Entry.Source == UE::SlateDebugger::Tests::TestContextSource;
	});
}
#endif

void FSlateDebuggerSubsystemTest::Define()
{
#if WITH_SLATE_DEBUGGING
	Describe("FocusRecording", [this]()
	{
		BeforeEach([this]()
		{
			USlateDebuggerSubsystem::Get()->StartFocusRecording(/*bCaptureCallstack*/ false, /*bCaptureContext*/ false, /*BufferSize*/ 256);
		});

		AfterEach([this]()
		{
			USlateDebuggerSubsystem::Get()->StopFocusRecording();
			USlateDebuggerSubsystem::Get()->ClearFocusLog();
		});

		It("Records a focus change with its widget path, which queries can omit", [this]()
		{
			const TSharedRef<SVerticalBox> Root = SNew(SVerticalBox);
			const TSharedRef<SButton> Leaf = SNew(SButton);
			FSlateDebugging::BroadcastFocusReceived(FFocusEvent(EFocusCause::SetDirectly, 0), FWeakWidgetPath(), nullptr, MakeWidgetPath({ Root, Leaf }), Leaf);

			TArray<FNavLogRecord> Events = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT("FocusReceived"));
			TestEqual(TEXT("One FocusReceived"), Events.Num(), 1);
			if (Events.Num() == 1)
			{
				TestEqual(TEXT("Focused widget"), Events[0].NewWidget.ClassName, FString(TEXT("SButton")));
				TestEqual(TEXT("Cause"), Events[0].FocusCause, FString(TEXT("SetDirectly")));
				TestEqual(TEXT("User"), Events[0].UserIndex, 0);
				TestTrue(TEXT("Compact path ends at the focused widget"), Events[0].NewWidgetPath.Num() > 0 && Events[0].NewWidgetPath.Last().ClassName == TEXT("SButton"));

				const FFocusPathResult Detail = USlateDebuggerSubsystem::Get()->GetFocusEventDetail(Events[0].Seq);
				TestEqual(TEXT("Detail keeps the full path"), Detail.FocusRecord.NewWidgetPath.Num(), 2);
				if (Detail.FocusRecord.NewWidgetPath.Num() == 2)
				{
					TestEqual(TEXT("Path starts at the root"), Detail.FocusRecord.NewWidgetPath[0].ClassName, FString(TEXT("SVerticalBox")));
				}
			}

			TArray<FNavLogRecord> Lean = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT(""), TEXT(""), -1, 50, /*bIncludePath*/ false);
			TestTrue(TEXT("Path omitted, leaf kept"), Lean.Num() == 1 && Lean[0].NewWidgetPath.IsEmpty() && Lean[0].NewWidget.ClassName == TEXT("SButton"));
		});

		It("Records an attempted navigation with its hit-test candidates", [this]()
		{
			const TSharedRef<SButton> Source = SNew(SButton);
			const TSharedRef<SCheckBox> Destination = SNew(SCheckBox);
			const TSharedRef<SSpacer> Rejected = SNew(SSpacer);

			FHittestGrid::FDebuggingFindNextFocusableWidgetArgs Search{ FArrangedWidget(Source, FGeometry()), EUINavigation::Down, FNavigationReply::Escape(), FArrangedWidget(Source, FGeometry()), 0, Destination };
			Search.IntermediateResults.Emplace(Rejected, HittestGridDebuggingText::DoesNotIntersect);
			Search.IntermediateResults.Emplace(Destination, HittestGridDebuggingText::Valid);
			FHittestGrid::OnFindNextFocusableWidgetExecuted.Broadcast(nullptr, Search);
			SimulateNavigation(Source, Destination, EUINavigation::Down);
			// Carries no payload; its effect shows up as a FocusReceived with cause Navigation.
			FSlateDebugging::BroadcastExecuteNavigation();

			TArray<FNavLogRecord> Events = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT("AttemptNavigation"));
			TestEqual(TEXT("One AttemptNavigation"), Events.Num(), 1);
			if (Events.Num() == 1)
			{
				TestEqual(TEXT("Direction"), Events[0].NavDirection, FString(TEXT("Down")));
				TestEqual(TEXT("Source"), Events[0].SourceWidget.ClassName, FString(TEXT("SButton")));
				TestEqual(TEXT("Destination"), Events[0].DestinationWidget.ClassName, FString(TEXT("SCheckBox")));
				TestEqual(TEXT("Both candidates"), Events[0].NavCandidates.Num(), 2);
				if (Events[0].NavCandidates.Num() == 2)
				{
					TestFalse(TEXT("Rejected candidate is not the winner"), Events[0].NavCandidates[0].bIsWinner);
					TestFalse(TEXT("Rejected candidate keeps its reason"), Events[0].NavCandidates[0].Reason.IsEmpty());
					TestTrue(TEXT("Destination is the winner"), Events[0].NavCandidates[1].bIsWinner);
				}
			}
			TestEqual(TEXT("ExecuteNavigation is not recorded"), USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT("ExecuteNavigation")).Num(), 0);
		});

		It("Ignores everything once recording has stopped", [this]()
		{
			USlateDebuggerSubsystem::Get()->StopFocusRecording();

			const TSharedRef<SButton> Button = SNew(SButton);
			SimulateKeyDown(EKeys::Down, Button);
			SimulateNavigation(Button, Button, EUINavigation::Down);
			SimulateFocusReceived(Button);

			TestEqual(TEXT("Nothing recorded"), USlateDebuggerSubsystem::Get()->GetFocusLogStatus().RecordCount, 0);
		});

		It("Reports status, clears the log and restarts sequence numbers on start", [this]()
		{
			SimulateFocusReceived(SNew(SButton));
			SimulateFocusReceived(SNew(SCheckBox));

			FNavLogStatus Status = USlateDebuggerSubsystem::Get()->GetFocusLogStatus();
			TestTrue(TEXT("Recording"), Status.bRecording);
			TestEqual(TEXT("Two records"), Status.RecordCount, 2);
			TestTrue(TEXT("Timestamps set"), Status.LastTimeSeconds >= Status.FirstTimeSeconds && Status.LastTimeSeconds > 0.0);

			USlateDebuggerSubsystem::Get()->ClearFocusLog();
			Status = USlateDebuggerSubsystem::Get()->GetFocusLogStatus();
			TestEqual(TEXT("Cleared"), Status.RecordCount, 0);
			TestTrue(TEXT("Still recording after clear"), Status.bRecording);
			TestEqual(TEXT("No events after clear"), USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT("")).Num(), 0);

			SimulateFocusReceived(SNew(SButton));
			USlateDebuggerSubsystem::Get()->StartFocusRecording(false, false, 256);
			SimulateFocusReceived(SNew(SCheckBox));

			TArray<FNavLogRecord> Events = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT(""));
			TestEqual(TEXT("Earlier events discarded"), Events.Num(), 1);
			if (Events.Num() == 1)
			{
				TestEqual(TEXT("Sequence starts again at 0"), Events[0].Seq, static_cast<int64>(0));
			}
		});

		It("Filters by widget name case insensitively and by user", [this]()
		{
			SimulateFocusReceived(SNew(SCheckBox), EFocusCause::Navigation, 0);
			SimulateFocusReceived(SNew(SSpacer), EFocusCause::Navigation, 1);

			TArray<FNavLogRecord> Events = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT("sCHECKbox"), TEXT(""));
			TestTrue(TEXT("Name matched the check box"), Events.Num() == 1 && Events[0].NewWidget.ClassName == TEXT("SCheckBox"));

			Events = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT(""), TEXT(""), 1);
			TestTrue(TEXT("User 1 matched the spacer"), Events.Num() == 1 && Events[0].NewWidget.ClassName == TEXT("SSpacer"));
			TestEqual(TEXT("-1 matches every user"), USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT(""), TEXT(""), -1).Num(), 2);
		});

		It("Filters by event type and by focus cause, dropping non-focus records", [this]()
		{
			const TSharedRef<SButton> Old = SNew(SButton);
			const TSharedRef<SCheckBox> New = SNew(SCheckBox);
			const FFocusEvent FocusEvent(EFocusCause::SetDirectly, 0);
			FSlateDebugging::BroadcastFocusChanging(FocusEvent, FWeakWidgetPath(), Old, MakeWidgetPath({ New }), New);
			FSlateDebugging::BroadcastFocusLost(FocusEvent, FWeakWidgetPath(), Old, MakeWidgetPath({ New }), New);
			FSlateDebugging::BroadcastFocusReceived(FocusEvent, FWeakWidgetPath(), Old, MakeWidgetPath({ New }), New);
			SimulateNavigation(Old, New, EUINavigation::Right);

			TArray<FNavLogRecord> Events = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT("focuslost"));
			TestEqual(TEXT("One FocusLost"), Events.Num(), 1);
			if (Events.Num() == 1)
			{
				TestTrue(TEXT("Typed FocusLost"), Events[0].EventType == ENavLogEventType::FocusLost);
				TestEqual(TEXT("Lost by the old widget"), Events[0].OldWidget.ClassName, FString(TEXT("SButton")));
			}
			TestEqual(TEXT("Empty type matches all four"), USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT("")).Num(), 4);

			SimulateFocusReceived(SNew(SSpacer), EFocusCause::Mouse);
			Events = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT(""), TEXT("mouse"));
			TestTrue(TEXT("Cause matched only the mouse focus"), Events.Num() == 1 && Events[0].NewWidget.ClassName == TEXT("SSpacer"));
			// The three SetDirectly focus records match; the navigation record has no cause and drops out.
			TestEqual(TEXT("Timeline applies the same cause filter"), USlateDebuggerSubsystem::Get()->GetFocusTimeline(200, TEXT(""), TEXT("SetDirectly")).Num(), 3);
		});

		It("Returns newest events first and honours MaxCount", [this]()
		{
			SimulateFocusReceived(SNew(SButton));
			SimulateFocusReceived(SNew(SCheckBox));

			TArray<FNavLogRecord> All = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT(""));
			TestEqual(TEXT("Both events returned"), All.Num(), 2);
			if (All.Num() == 2)
			{
				TestEqual(TEXT("Newest first"), All[0].NewWidget.ClassName, FString(TEXT("SCheckBox")));
				TestTrue(TEXT("Sequence descends"), All[0].Seq > All[1].Seq);
			}

			TArray<FNavLogRecord> Limited = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT(""), TEXT(""), -1, 1);
			TestEqual(TEXT("MaxCount honoured"), Limited.Num(), 1);
			if (Limited.Num() == 1)
			{
				TestEqual(TEXT("Kept the newest"), Limited[0].NewWidget.ClassName, FString(TEXT("SCheckBox")));
			}
		});

		It("Returns the timeline oldest first", [this]()
		{
			const TSharedRef<SButton> Source = SNew(SButton);
			const TSharedRef<SCheckBox> Destination = SNew(SCheckBox);
			SimulateKeyDown(EKeys::Down, Source);
			SimulateNavigation(Source, Destination, EUINavigation::Down);
			SimulateFocusReceived(Destination, EFocusCause::Navigation);

			TArray<FNavLogTimelineEntry> Timeline = USlateDebuggerSubsystem::Get()->GetFocusTimeline();
			TestEqual(TEXT("Three entries"), Timeline.Num(), 3);
			if (Timeline.Num() == 3)
			{
				TestTrue(TEXT("Input first"), Timeline[0].EventType == ENavLogEventType::Input);
				TestEqual(TEXT("Input carries its key"), Timeline[0].KeyName, FString(TEXT("Down")));
				TestTrue(TEXT("Navigation second"), Timeline[1].EventType == ENavLogEventType::AttemptNavigation);
				TestTrue(TEXT("Focus last"), Timeline[2].EventType == ENavLogEventType::FocusReceived);
				TestTrue(TEXT("Sequence ascends"), Timeline[0].Seq < Timeline[1].Seq && Timeline[1].Seq < Timeline[2].Seq);
				TestTrue(TEXT("Focus entry names the focused leaf"), Timeline[2].ToLeaf.StartsWith(TEXT("SCheckBox")));
			}

			TArray<FNavLogTimelineEntry> Capped = USlateDebuggerSubsystem::Get()->GetFocusTimeline(1);
			TestTrue(TEXT("MaxCount keeps the newest"), Capped.Num() == 1 && Capped[0].EventType == ENavLogEventType::FocusReceived);
		});

		It("Reconstructs the causal chain for the Nth most recent focus of a widget", [this]()
		{
			const TSharedRef<SButton> Source = SNew(SButton);
			const TSharedRef<SCheckBox> Target = SNew(SCheckBox);
			SimulateKeyDown(EKeys::Down, Source);
			SimulateNavigation(Source, Target, EUINavigation::Down);
			SimulateFocusReceived(Target, EFocusCause::Navigation);
			SimulateKeyDown(EKeys::Up, Source);
			SimulateNavigation(Source, Target, EUINavigation::Up);
			SimulateFocusReceived(Target, EFocusCause::Navigation);

			const FFocusPathResult Latest = USlateDebuggerSubsystem::Get()->ReconstructFocusPath(TEXT("scheckbox"), 0);
			TestTrue(TEXT("Latest found"), Latest.bFound);
			TestEqual(TEXT("Latest came from navigating up"), Latest.NavigationRecord.NavDirection, FString(TEXT("Up")));
			TestEqual(TEXT("Latest came from the Up key"), Latest.InputRecord.KeyName, FName(TEXT("Up")));
			TestFalse(TEXT("Latest is not ambiguous"), Latest.bCorrelationAmbiguous);

			const FFocusPathResult Previous = USlateDebuggerSubsystem::Get()->ReconstructFocusPath(TEXT("SCheckBox"), 1);
			TestTrue(TEXT("Previous found"), Previous.bFound);
			TestEqual(TEXT("Previous came from navigating down"), Previous.NavigationRecord.NavDirection, FString(TEXT("Down")));
			TestEqual(TEXT("Previous came from the Down key"), Previous.InputRecord.KeyName, FName(TEXT("Down")));

			TestFalse(TEXT("No third occurrence"), USlateDebuggerSubsystem::Get()->ReconstructFocusPath(TEXT("SCheckBox"), 2).bFound);
		});

		It("Keeps detail lookups by seq exact after the buffer evicts", [this]()
		{
			USlateDebuggerSubsystem::Get()->StartFocusRecording(false, false, FNavLogRecorderConfig::MinBufferSize);
			SimulateFocusReceived(SNew(SButton));
			SimulateFocusReceived(SNew(SCheckBox));
			for (int32 Index = 0; Index < FNavLogRecorderConfig::MinBufferSize - 1; ++Index)
			{
				SimulateFocusReceived(SNew(SSpacer));
			}

			TestEqual(TEXT("One record dropped"), USlateDebuggerSubsystem::Get()->GetFocusLogStatus().DroppedCount, 1);
			TestFalse(TEXT("Seq 0 was evicted"), USlateDebuggerSubsystem::Get()->GetFocusEventDetail(0).bFound);

			const FFocusPathResult Detail = USlateDebuggerSubsystem::Get()->GetFocusEventDetail(1);
			TestTrue(TEXT("Seq 1 survives"), Detail.bFound);
			TestEqual(TEXT("Seq 1 is that exact record"), Detail.FocusRecord.Seq, static_cast<int64>(1));
			TestEqual(TEXT("Seq 1 is the check box focus"), Detail.FocusRecord.NewWidget.ClassName, FString(TEXT("SCheckBox")));
		});

		It("Reports the live focus for a user", [this]()
		{
			const FNavLogRecord KeyboardFocus = USlateDebuggerSubsystem::Get()->GetCurrentFocus(-1);
			TestTrue(TEXT("Reported as FocusReceived"), KeyboardFocus.EventType == ENavLogEventType::FocusReceived);
			if (FSlateApplication::IsInitialized())
			{
				TestEqual(TEXT("-1 resolves to the keyboard user"), KeyboardFocus.UserIndex, FSlateApplication::Get().GetUserIndexForKeyboard());
				TestEqual(TEXT("An explicit user is honoured"), USlateDebuggerSubsystem::Get()->GetCurrentFocus(1).UserIndex, 1);
			}
		});

		It("Answers queries before anything is recorded", [this]()
		{
			USlateDebuggerSubsystem::Get()->StopFocusRecording();
			USlateDebuggerSubsystem::Get()->ClearFocusLog();

			TestEqual(TEXT("No records"), USlateDebuggerSubsystem::Get()->GetFocusLogStatus().RecordCount, 0);
			TestEqual(TEXT("No events"), USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT("")).Num(), 0);
			TestEqual(TEXT("No timeline"), USlateDebuggerSubsystem::Get()->GetFocusTimeline().Num(), 0);
			TestFalse(TEXT("No path"), USlateDebuggerSubsystem::Get()->ReconstructFocusPath(TEXT("SButton")).bFound);
			TestFalse(TEXT("No detail"), USlateDebuggerSubsystem::Get()->GetFocusEventDetail(0).bFound);

			// The subsystem's buffer has usually been sized by an earlier test; a never-started recorder has not.
			FSlateNavigationRecorder NeverStarted;
			TArray<FNavLogRecord> Records;
			NeverStarted.GetRecordsNewestFirst(Records);
			TestEqual(TEXT("Never-started recorder holds nothing"), Records.Num(), 0);
			TestEqual(TEXT("Never-started recorder reports nothing"), NeverStarted.GetStatus().RecordCount, 0);
		});

		It("Records key and KeyChar input but skips noisy pointer input", [this]()
		{
			const TSharedRef<SButton> Button = SNew(SButton);
			// KeyChar arrives as an FCharacterEvent; reading it as an FKeyEvent crashed.
			const FCharacterEvent CharacterEvent(TEXT('a'), FModifierKeysState(), 0, false);
			{
				FSlateDebugging::FScopeProcessInputEvent ProcessScope(ESlateDebuggingInputEvent::KeyChar, CharacterEvent);
				FSlateDebugging::BroadcastInputEvent(ESlateDebuggingInputEvent::KeyChar, &CharacterEvent, FReply::Handled(), Button);
			}
			FSlateDebugging::BroadcastInputEvent(ESlateDebuggingInputEvent::MouseMove, nullptr, FReply::Unhandled(), Button);
			FSlateDebugging::BroadcastNoReplyInputEvent(ESlateDebuggingInputEvent::MouseEnter, nullptr, Button);
			FSlateDebugging::BroadcastNoReplyInputEvent(ESlateDebuggingInputEvent::MouseLeave, nullptr, Button);
			SimulateKeyDown(EKeys::Enter, Button);

			TArray<FNavLogRecord> Events = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT("Input"));
			TestEqual(TEXT("Only the KeyChar and key inputs recorded"), Events.Num(), 2);
			if (Events.Num() == 2)
			{
				TestEqual(TEXT("The key"), Events[0].KeyName, FName(TEXT("Enter")));
				TestTrue(TEXT("KeyChar carries no key name"), Events[1].KeyName.IsNone());
			}
		});

		It("Ignores events from its own tab", [this]()
		{
			const TSharedRef<SVerticalBox> OwnRoot = SNew(SVerticalBox);
			const TSharedRef<SButton> Inside = SNew(SButton);
			OwnRoot->AddSlot()[ Inside ];
			const TSharedRef<SCheckBox> Outside = SNew(SCheckBox);
			FSlateNavigationRecorder& Recorder = USlateDebuggerSubsystem::Get()->GetNavigationRecorder();
			Recorder.SetOwnWindowRoot(OwnRoot);

			const FFocusEvent FocusEvent(EFocusCause::SetDirectly, 0);
			FSlateDebugging::BroadcastFocusReceived(FocusEvent, FWeakWidgetPath(), nullptr, MakeWidgetPath({ OwnRoot, Inside }), Inside);
			// Focus leaving the tab: only the old widget is ours.
			FSlateDebugging::BroadcastFocusLost(FocusEvent, FWeakWidgetPath(), Inside, MakeWidgetPath({ Outside }), Outside);
			SimulateNavigation(Inside, Outside, EUINavigation::Down);
			SimulateKeyDown(EKeys::Enter, Inside);
			const int32 OwnRecords = USlateDebuggerSubsystem::Get()->GetFocusLogStatus().RecordCount;

			SimulateFocusReceived(Outside);
			const int32 AllRecords = USlateDebuggerSubsystem::Get()->GetFocusLogStatus().RecordCount;
			Recorder.ClearOwnWindowRootIf(&OwnRoot.Get());

			TestEqual(TEXT("Nothing from inside the tab"), OwnRecords, 0);
			TestEqual(TEXT("Focus outside the tab is recorded"), AllRecords, 1);
		});

		It("Captures a callstack only when asked", [this]()
		{
			USlateDebuggerSubsystem::Get()->StartFocusRecording(/*bCaptureCallstack*/ true, false, 256);
			SimulateFocusReceived(SNew(SButton));
			TestTrue(TEXT("Callstack when requested"), USlateDebuggerSubsystem::Get()->ReconstructFocusPath(TEXT("SButton")).Callstack.Num() > 0);

			USlateDebuggerSubsystem::Get()->StartFocusRecording(/*bCaptureCallstack*/ false, false, 256);
			SimulateFocusReceived(SNew(SButton));
			TestEqual(TEXT("No callstack otherwise"), USlateDebuggerSubsystem::Get()->ReconstructFocusPath(TEXT("SButton")).Callstack.Num(), 0);
		});

		It("Rejects a buffer size outside the documented range", [this]()
		{
			USlateDebuggerSubsystem::Get()->StopFocusRecording();
			AddExpectedError(TEXT("StartFocusRecording: BufferSize must be between"), EAutomationExpectedErrorFlags::Contains, 0);

			FString BelowMinMessage;
			{
				FScopedScriptExceptionCapture Capture;
				FScopedScriptExceptionCapture::CallWithinScriptContext([]()
				{
					USlateDebuggerSubsystem::Get()->StartFocusRecording(false, false, FNavLogRecorderConfig::MinBufferSize - 1);
				});
				BelowMinMessage = Capture.GetCapturedMessage();
			}
			TestTrue(TEXT("Below the minimum raises"), BelowMinMessage.Contains(TEXT("BufferSize must be between")));
			TestFalse(TEXT("Below the minimum is not recording"), USlateDebuggerSubsystem::Get()->GetFocusLogStatus().bRecording);

			FString AboveMaxMessage;
			{
				FScopedScriptExceptionCapture Capture;
				FScopedScriptExceptionCapture::CallWithinScriptContext([]()
				{
					USlateDebuggerSubsystem::Get()->StartFocusRecording(false, false, FNavLogRecorderConfig::MaxBufferSize + 1);
				});
				AboveMaxMessage = Capture.GetCapturedMessage();
			}
			TestTrue(TEXT("Above the maximum raises"), AboveMaxMessage.Contains(TEXT("BufferSize must be between")));
			TestFalse(TEXT("Above the maximum is not recording"), USlateDebuggerSubsystem::Get()->GetFocusLogStatus().bRecording);

			USlateDebuggerSubsystem::Get()->StartFocusRecording(false, false, FNavLogRecorderConfig::MinBufferSize);
			TestTrue(TEXT("The minimum itself is accepted"), USlateDebuggerSubsystem::Get()->GetFocusLogStatus().bRecording);
		});

		It("Rejects a MaxCount below 1", [this]()
		{
			AddExpectedError(TEXT("MaxCount must be at least 1"), EAutomationExpectedErrorFlags::Contains, 2);

			FString EventsMessage;
			{
				FScopedScriptExceptionCapture Capture;
				FScopedScriptExceptionCapture::CallWithinScriptContext([]()
				{
					USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT(""), TEXT(""), -1, 0);
				});
				EventsMessage = Capture.GetCapturedMessage();
			}
			TestTrue(TEXT("GetFocusEvents raises for 0"), EventsMessage.Contains(TEXT("MaxCount must be at least 1")));

			FString TimelineMessage;
			{
				FScopedScriptExceptionCapture Capture;
				FScopedScriptExceptionCapture::CallWithinScriptContext([]()
				{
					USlateDebuggerSubsystem::Get()->GetFocusTimeline(-1);
				});
				TimelineMessage = Capture.GetCapturedMessage();
			}
			TestTrue(TEXT("GetFocusTimeline raises for -1"), TimelineMessage.Contains(TEXT("MaxCount must be at least 1")));
		});

		It("Rejects an unknown event type or focus cause filter", [this]()
		{
			AddExpectedError(TEXT("Unknown EventTypeFilter"), EAutomationExpectedErrorFlags::Contains, 0);
			AddExpectedError(TEXT("Unknown FocusCauseFilter"), EAutomationExpectedErrorFlags::Contains, 0);

			FString EventTypeMessage;
			{
				FScopedScriptExceptionCapture Capture;
				FScopedScriptExceptionCapture::CallWithinScriptContext([]()
				{
					USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT("FocusRecieved"));
				});
				EventTypeMessage = Capture.GetCapturedMessage();
			}
			TestTrue(TEXT("Misspelled event type raises"), EventTypeMessage.Contains(TEXT("Unknown EventTypeFilter 'FocusRecieved'")));

			FString CauseMessage;
			{
				FScopedScriptExceptionCapture Capture;
				FScopedScriptExceptionCapture::CallWithinScriptContext([]()
				{
					USlateDebuggerSubsystem::Get()->GetFocusTimeline(200, TEXT(""), TEXT("Keyboard"));
				});
				CauseMessage = Capture.GetCapturedMessage();
			}
			TestTrue(TEXT("Unknown focus cause raises"), CauseMessage.Contains(TEXT("Unknown FocusCauseFilter 'Keyboard'")));

			FScopedScriptExceptionCapture Capture;
			FScopedScriptExceptionCapture::CallWithinScriptContext([]()
			{
				USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT("focusreceived"), TEXT("mouse"));
			});
			TestTrue(TEXT("Known names are accepted, case-insensitively"), Capture.GetCapturedMessage().IsEmpty());
		});

		Describe("FocusContext", [this]()
		{
			BeforeEach([this]()
			{
				IModularFeatures::Get().RegisterModularFeature(ISlateDebuggerFocusContextProvider::GetModularFeatureName(), &ContextProvider);
				USlateDebuggerSubsystem::Get()->StartFocusRecording(false, /*bCaptureContext*/ true, 256);
			});

			AfterEach([this]()
			{
				IModularFeatures::Get().UnregisterModularFeature(ISlateDebuggerFocusContextProvider::GetModularFeatureName(), &ContextProvider);
			});

			It("Adds provider context to focus records, events and reconstructed paths", [this]()
			{
				const TSharedRef<SButton> Source = SNew(SButton);
				SimulateNavigation(Source, Source, EUINavigation::Down, 1);
				SimulateFocusReceived(Source, EFocusCause::Navigation, 1);

				TArray<FNavLogRecord> Focus = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT("FocusReceived"));
				TestTrue(TEXT("FocusReceived carries the provider's entry"), Focus.Num() == 1 && HasTestContext(Focus[0].Context));
				if (Focus.Num() == 1)
				{
					const FNavLogContextEntry* Entry = Focus[0].Context.FindByPredicate([](const FNavLogContextEntry& Candidate)
					{
						return Candidate.Source == UE::SlateDebugger::Tests::TestContextSource;
					});
					TestTrue(TEXT("Provider was asked about the focused user"), Entry && Entry->Value == TEXT("1"));
				}

				TArray<FNavLogRecord> Navigation = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT("AttemptNavigation"));
				TestTrue(TEXT("Non-focus records carry no context"), Navigation.Num() == 1 && Navigation[0].Context.IsEmpty());

				const FFocusPathResult Path = USlateDebuggerSubsystem::Get()->ReconstructFocusPath(TEXT("SButton"));
				TestTrue(TEXT("Reconstructed path surfaces the context"), Path.bFound && HasTestContext(Path.Context));
			});

			It("Adds no context when capture is off or the provider is unregistered", [this]()
			{
				USlateDebuggerSubsystem::Get()->StartFocusRecording(false, /*bCaptureContext*/ false, 256);
				SimulateFocusReceived(SNew(SButton));
				TArray<FNavLogRecord> Focus = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT("FocusReceived"));
				TestTrue(TEXT("No provider entry with capture off"), Focus.Num() == 1 && !HasTestContext(Focus[0].Context));

				USlateDebuggerSubsystem::Get()->StartFocusRecording(false, /*bCaptureContext*/ true, 256);
				IModularFeatures::Get().UnregisterModularFeature(ISlateDebuggerFocusContextProvider::GetModularFeatureName(), &ContextProvider);
				SimulateFocusReceived(SNew(SButton));
				Focus = USlateDebuggerSubsystem::Get()->GetFocusEvents(TEXT(""), TEXT("FocusReceived"));
				TestTrue(TEXT("No provider entry once unregistered"), Focus.Num() == 1 && !HasTestContext(Focus[0].Context));
			});
		});
	});
#endif // WITH_SLATE_DEBUGGING

	Describe("Toolset", [this]()
	{
		It("Is a toolset provider that dispatches to the editor subsystem and hides from restricted hosts", [this]()
		{
			const UClass* SubsystemClass = USlateDebuggerSubsystem::StaticClass();
			TestTrue(TEXT("Implements IToolsetProvider"), SubsystemClass->ImplementsInterface(UToolsetProvider::StaticClass()));

			const IToolsetProvider* Provider = Cast<IToolsetProvider>(SubsystemClass->GetDefaultObject());
			if (TestNotNull(TEXT("Native provider"), Provider))
			{
				TestTrue(TEXT("Uses live instance dispatch"), Provider->UsesInstanceDispatch());
				TestTrue(TEXT("Dispatches to the editor subsystem"), Provider->ResolveToolDispatchTarget() == USlateDebuggerSubsystem::Get());
			}

			const TStrongObjectPtr<USlateDebuggerTestPermissionProvider> Permissions(NewObject<USlateDebuggerTestPermissionProvider>());
			TestFalse(TEXT("Visible to an unrestricted host"), IToolsetProvider::Execute_IsToolsetHidden(SubsystemClass->GetDefaultObject(), Permissions.Get()));
			Permissions->bRestricted = true;
			TestTrue(TEXT("Hidden from a restricted host"), IToolsetProvider::Execute_IsToolsetHidden(SubsystemClass->GetDefaultObject(), Permissions.Get()));
		});

		It("Executes a tool through the registry", [this]()
		{
			UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			if (!TestNotNull(TEXT("Registry"), Registry))
			{
				return;
			}

			TFuture<TValueOrError<FString, FString>> Result = Registry->ExecuteTool(
				UE::ToolsetRegistry::FToolDescriptor{TEXT("SlateDebugger.SlateDebuggerSubsystem"), TEXT("GetFocusLogStatus")}, TEXT("{}"));
			if (!TestTrue(TEXT("Read operation completes synchronously"), Result.IsReady()))
			{
				return;
			}

			const TValueOrError<FString, FString> Value = Result.Get();
			TestTrue(TEXT("Registry dispatch succeeds"), Value.HasValue());
			if (Value.HasValue())
			{
				TestTrue(TEXT("Returns the recording status"), Value.GetValue().Contains(TEXT("bRecording")));
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
