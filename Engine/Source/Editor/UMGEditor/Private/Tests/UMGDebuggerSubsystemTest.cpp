// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "UMGEditorTestFlags.h"
#include "UMGEditorTestLifetimeWidget.h"
#include "UMGEditorTestWidgets.h"
#include "Debugging/UMGDebuggerSubsystem.h"
#include "Debugging/WidgetLifetimeRecorder.h"
#include "CoreMinimal.h"
#include "Debugging/SlateDebugging.h"
#include "Widgets/InvalidateWidgetReason.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SWidget.h"
#include "Misc/AutomationTest.h"
#include "Blueprint/UserWidget.h"
#include "Debugging/UMGDebugging.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(
	FUMGDebuggerSubsystemTest,
	"Editor.UMG.UMGDebuggerSubsystem",
	UE::UMGEditor::Tests::Flags)

int32 TestCounter = 0;

/** Unique per run so filters cannot pick up widgets created by other tests or by the editor itself. */
FString MakeProbeName(const FString& Suffix);

/**
 * Stand in for the engine's own path. UUserWidget::NativeConstruct and NativeDestruct broadcast
 * these same events, but reaching them needs a live Slate hierarchy and an owning player;
 * broadcasting here exercises everything the recorder owns, which is the binding and the handlers.
 */
void SimulateEnteringHierarchy(UUserWidget* Widget);
void SimulateLeavingHierarchy(UUserWidget* Widget);

/** Widgets are only recorded once they enter the hierarchy, so every probe has to be shown. */
UUMGEditorTestLifetimeWidget* MakeShownProbe(const FString& Name);

END_DEFINE_SPEC(FUMGDebuggerSubsystemTest)

FString FUMGDebuggerSubsystemTest::MakeProbeName(const FString& Suffix)
{
	return FString::Printf(TEXT("LifetimeProbe_%d_%s"), TestCounter++, *Suffix);
}

void FUMGDebuggerSubsystemTest::SimulateEnteringHierarchy(UUserWidget* Widget)
{
	UE::UMG::FDebugging::BroadcastUserWidgetConstructed(Widget);
}

void FUMGDebuggerSubsystemTest::SimulateLeavingHierarchy(UUserWidget* Widget)
{
	UE::UMG::FDebugging::BroadcastUserWidgetDestructed(Widget);
}

UUMGEditorTestLifetimeWidget* FUMGDebuggerSubsystemTest::MakeShownProbe(const FString& Name)
{
	UUMGEditorTestLifetimeWidget* Widget = NewObject<UUMGEditorTestLifetimeWidget>(GetTransientPackage(), FName(*Name));
	SimulateEnteringHierarchy(Widget);
	return Widget;
}

void FUMGDebuggerSubsystemTest::Define()
{
	Describe("WidgetLifetimeLogger", [this]()
	{
		BeforeEach([this]()
		{
			UUMGDebuggerSubsystem::Get()->StartWidgetLifetimeLogging();
		});

		AfterEach([this]()
		{
			UUMGDebuggerSubsystem::Get()->StopWidgetLifetimeLogging();
			UUMGDebuggerSubsystem::Get()->ClearWidgetLifetimeLog();
		});

		It("Records a widget entering the hierarchy", [this]()
		{
			const FString ProbeName = MakeProbeName(TEXT("Constructed"));
			UUMGEditorTestLifetimeWidget* Widget = MakeShownProbe(ProbeName);
			TestNotNull(TEXT("Widget constructed"), Widget);

			TArray<FUMGWidgetLifetimeEvent> Events =
				UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("Constructed"));

			TestEqual(TEXT("One Constructed event"), Events.Num(), 1);
			if (Events.Num() == 1)
			{
				TestEqual(TEXT("Widget name"), Events[0].WidgetName, ProbeName);
				TestEqual(TEXT("Class name"), Events[0].ClassName, FString(TEXT("UMGEditorTestLifetimeWidget")));
				TestFalse(TEXT("Path name populated"), Events[0].PathName.IsEmpty());
				TestFalse(TEXT("Object id populated"), Events[0].ObjectId.IsEmpty());
			}
		});

		It("Ignores a widget that is never shown", [this]()
		{
			const FString ProbeName = MakeProbeName(TEXT("NeverShown"));
			UUMGEditorTestLifetimeWidget* Widget = NewObject<UUMGEditorTestLifetimeWidget>(GetTransientPackage(), FName(*ProbeName));
			TestNotNull(TEXT("Widget constructed"), Widget);

			TArray<FUMGWidgetLifetimeEvent> Events = UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName);

			TestEqual(TEXT("Allocating a widget records nothing"), Events.Num(), 0);
		});

		It("Records teardown when the widget leaves the hierarchy", [this]()
		{
			const FString ProbeName = MakeProbeName(TEXT("Destruct"));
			UUMGEditorTestLifetimeWidget* Widget = MakeShownProbe(ProbeName);

			TArray<FUMGWidgetLifetimeEvent> ConstructedEvents =
				UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("Constructed"));
			TestEqual(TEXT("One Constructed event"), ConstructedEvents.Num(), 1);

			SimulateLeavingHierarchy(Widget);

			TArray<FUMGWidgetLifetimeEvent> DestructedEvents =
				UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("Destructed"));

			TestEqual(TEXT("One Destructed event"), DestructedEvents.Num(), 1);
			if (DestructedEvents.Num() == 1 && ConstructedEvents.Num() == 1)
			{
				TestEqual(TEXT("Widget name"), DestructedEvents[0].WidgetName, ProbeName);
				TestEqual(TEXT("Shares the Constructed event's object id"), DestructedEvents[0].ObjectId, ConstructedEvents[0].ObjectId);
				TestFalse(TEXT("Path name populated"), DestructedEvents[0].PathName.IsEmpty());
			}
		});

		It("Records a pair every time a pooled widget is shown and hidden", [this]()
		{
			const FString ProbeName = MakeProbeName(TEXT("Repeat"));
			UUMGEditorTestLifetimeWidget* Widget = MakeShownProbe(ProbeName);

			SimulateLeavingHierarchy(Widget);
			SimulateEnteringHierarchy(Widget);
			SimulateLeavingHierarchy(Widget);

			TArray<FUMGWidgetLifetimeEvent> ConstructedEvents =
				UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("Constructed"));
			TestEqual(TEXT("One Constructed event per showing"), ConstructedEvents.Num(), 2);

			TArray<FUMGWidgetLifetimeEvent> DestructedEvents =
				UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("Destructed"));
			TestEqual(TEXT("One Destructed event per removal"), DestructedEvents.Num(), 2);
		});

		It("Ignores everything once recording has stopped", [this]()
		{
			const FString ProbeName = MakeProbeName(TEXT("AfterStop"));
			UUMGEditorTestLifetimeWidget* Widget = NewObject<UUMGEditorTestLifetimeWidget>(GetTransientPackage(), FName(*ProbeName));

			UUMGDebuggerSubsystem::Get()->StopWidgetLifetimeLogging();
			SimulateEnteringHierarchy(Widget);
			SimulateLeavingHierarchy(Widget);

			TArray<FUMGWidgetLifetimeEvent> Events = UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName);
			TestEqual(TEXT("No events"), Events.Num(), 0);
		});

		It("Filters by class", [this]()
		{
			const FString PlainName = MakeProbeName(TEXT("Plain"));
			const FString BindingsName = MakeProbeName(TEXT("Bindings"));
			UUMGEditorTestLifetimeWidget* Plain = MakeShownProbe(PlainName);
			UUMGEditorTestWidgetWithBindings* WithBindings =
				NewObject<UUMGEditorTestWidgetWithBindings>(GetTransientPackage(), FName(*BindingsName));
			SimulateEnteringHierarchy(WithBindings);

			TArray<FUMGWidgetLifetimeEvent> Events =
				UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(TEXT("LifetimeProbe_"), TEXT("WithBindings"), TEXT("Constructed"));

			TestEqual(TEXT("Only one class matches"), Events.Num(), 1);
			if (Events.Num() == 1)
			{
				TestEqual(TEXT("Widget name"), Events[0].WidgetName, BindingsName);
			}

			// Keeps both alive until the assertions are done.
			TestNotNull(TEXT("Plain widget constructed"), Plain);
			TestNotNull(TEXT("Bindings widget constructed"), WithBindings);
		});

		It("Matches name and class filters case insensitively", [this]()
		{
			const FString ProbeName = MakeProbeName(TEXT("CaseCheck"));
			UUMGEditorTestLifetimeWidget* Widget = MakeShownProbe(ProbeName);
			TestNotNull(TEXT("Widget constructed"), Widget);

			TArray<FUMGWidgetLifetimeEvent> Events =
				UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName.ToLower(), TEXT("uMgEdItOrTeStLiFeTiMe"), TEXT("cOnStRuCtEd"));

			TestEqual(TEXT("One event"), Events.Num(), 1);
		});

		It("Excludes the other event type", [this]()
		{
			const FString ProbeName = MakeProbeName(TEXT("TypeFilter"));
			UUMGEditorTestLifetimeWidget* Widget = MakeShownProbe(ProbeName);
			TestNotNull(TEXT("Widget constructed"), Widget);

			TArray<FUMGWidgetLifetimeEvent> DestructedEvents =
				UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("Destructed"));

			TestEqual(TEXT("Widget still in the hierarchy has no Destructed event"), DestructedEvents.Num(), 0);
		});

		It("Returns nothing for an unknown event type filter", [this]()
		{
			const FString ProbeName = MakeProbeName(TEXT("BadFilter"));
			UUMGEditorTestLifetimeWidget* Widget = MakeShownProbe(ProbeName);
			TestNotNull(TEXT("Widget constructed"), Widget);

			// RaiseScriptError fires through Blueprint VM (visible to AI), not in direct C++ calls
			TArray<FUMGWidgetLifetimeEvent> Events =
				UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("Destroyed"));

			TestEqual(TEXT("No events"), Events.Num(), 0);
		});

		It("Returns newest events first and honours MaxCount", [this]()
		{
			const FString FirstName = MakeProbeName(TEXT("Order"));
			const FString LastName = MakeProbeName(TEXT("Order"));
			UUMGEditorTestLifetimeWidget* First = MakeShownProbe(FirstName);
			UUMGEditorTestLifetimeWidget* Last = MakeShownProbe(LastName);

			TArray<FUMGWidgetLifetimeEvent> AllEvents =
				UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(TEXT("_Order"), TEXT(""), TEXT("Constructed"), 0);
			TestEqual(TEXT("Both events returned when MaxCount is 0"), AllEvents.Num(), 2);
			if (AllEvents.Num() == 2)
			{
				TestEqual(TEXT("Newest first"), AllEvents[0].WidgetName, LastName);
				TestTrue(TEXT("Sequence descends"), AllEvents[0].Seq > AllEvents[1].Seq);
			}

			TArray<FUMGWidgetLifetimeEvent> Limited =
				UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(TEXT("_Order"), TEXT(""), TEXT("Constructed"), 1);
			TestEqual(TEXT("MaxCount honoured"), Limited.Num(), 1);
			if (Limited.Num() == 1)
			{
				TestEqual(TEXT("Kept the newest"), Limited[0].WidgetName, LastName);
			}

			TestNotNull(TEXT("First constructed"), First);
			TestNotNull(TEXT("Last constructed"), Last);
		});

		It("Reports status and clears the log", [this]()
		{
			const FString ProbeName = MakeProbeName(TEXT("Status"));
			UUMGEditorTestLifetimeWidget* Widget = MakeShownProbe(ProbeName);
			TestNotNull(TEXT("Widget constructed"), Widget);

			FUMGWidgetLifetimeLogStatus Status = UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeLogStatus();
			TestTrue(TEXT("Recording"), Status.bRecording);
			TestTrue(TEXT("Events held"), Status.RecordCount > 0);
			TestTrue(TEXT("Timestamps set"), Status.LastTimeSeconds > 0.0);

			UUMGDebuggerSubsystem::Get()->ClearWidgetLifetimeLog();
			Status = UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeLogStatus();
			TestEqual(TEXT("Cleared"), Status.RecordCount, 0);
			TestTrue(TEXT("Still recording after clear"), Status.bRecording);

			UUMGDebuggerSubsystem::Get()->StopWidgetLifetimeLogging();
			Status = UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeLogStatus();
			TestFalse(TEXT("Stopped"), Status.bRecording);
		});

		It("Serves a viewer only the events it has not seen", [this]()
		{
			FWidgetLifetimeRecorder& Recorder = UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeRecorder();
			const FString ProbeName = MakeProbeName(TEXT("AfterSeq"));
			UUMGEditorTestLifetimeWidget* Widget = MakeShownProbe(ProbeName);
			SimulateLeavingHierarchy(Widget);
			SimulateEnteringHierarchy(Widget);

			TArray<FUMGWidgetLifetimeEvent> All;
			Recorder.GetEventsAfterSeq(INDEX_NONE, All);
			TestEqual(TEXT("Three events retained"), All.Num(), 3);
			TestEqual(TEXT("Oldest first"), All[0].Seq, static_cast<int64>(0));
			TestEqual(TEXT("NextSeq points past the newest"), Recorder.GetNextSeq(), static_cast<int64>(3));

			TArray<FUMGWidgetLifetimeEvent> Tail;
			Recorder.GetEventsAfterSeq(1, Tail);
			TestEqual(TEXT("Only the event after seq 1"), Tail.Num(), 1);
			if (Tail.Num() == 1)
			{
				TestEqual(TEXT("Which is seq 2"), Tail[0].Seq, static_cast<int64>(2));
			}

			Recorder.GetEventsAfterSeq(2, Tail);
			TestEqual(TEXT("Nothing after the newest"), Tail.Num(), 0);

			FUMGWidgetLifetimeEvent BySeq;
			TestTrue(TEXT("Seq 1 is found"), Recorder.TryGetEventBySeq(1, BySeq));
			TestTrue(TEXT("Seq 1 is the teardown"), BySeq.EventType == EUMGWidgetLifetimeEventType::Destructed);
			TestFalse(TEXT("Seq 3 was never recorded"), Recorder.TryGetEventBySeq(3, BySeq));
			TestFalse(TEXT("Negative seq is rejected"), Recorder.TryGetEventBySeq(-1, BySeq));
		});

		It("Keeps seq lookups exact after the ring buffer evicts", [this]()
		{
			FWidgetLifetimeRecorder& Recorder = UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeRecorder();
			Recorder.Start(2);
			const FString ProbeName = MakeProbeName(TEXT("Evict"));
			UUMGEditorTestLifetimeWidget* Widget = MakeShownProbe(ProbeName);
			SimulateLeavingHierarchy(Widget);
			SimulateEnteringHierarchy(Widget);

			FUMGWidgetLifetimeEvent Event;
			TestFalse(TEXT("Seq 0 was evicted"), Recorder.TryGetEventBySeq(0, Event));
			TestTrue(TEXT("Seq 1 survives"), Recorder.TryGetEventBySeq(1, Event));
			TestTrue(TEXT("Seq 2 survives"), Recorder.TryGetEventBySeq(2, Event));

			TArray<FUMGWidgetLifetimeEvent> Tail;
			Recorder.GetEventsAfterSeq(INDEX_NONE, Tail);
			TestEqual(TEXT("Everything retained starts at the oldest survivor"), Tail.Num() > 0 ? Tail[0].Seq : INDEX_NONE, static_cast<int64>(1));
		});

		It("Bumps the epoch on Start and Clear so viewers can detect a reset", [this]()
		{
			FWidgetLifetimeRecorder& Recorder = UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeRecorder();
			const int64 Before = Recorder.GetEpoch();

			MakeShownProbe(MakeProbeName(TEXT("Epoch")));
			TestEqual(TEXT("Recording events does not change the epoch"), Recorder.GetEpoch(), Before);

			UUMGDebuggerSubsystem::Get()->ClearWidgetLifetimeLog();
			TestEqual(TEXT("Clear bumps the epoch"), Recorder.GetEpoch(), Before + 1);
			TestEqual(TEXT("Clear resets NextSeq"), Recorder.GetNextSeq(), static_cast<int64>(0));

			UUMGDebuggerSubsystem::Get()->StartWidgetLifetimeLogging();
			TestEqual(TEXT("Start bumps the epoch"), Recorder.GetEpoch(), Before + 2);

			UUMGDebuggerSubsystem::Get()->StopWidgetLifetimeLogging();
			TestEqual(TEXT("Stop leaves the epoch alone"), Recorder.GetEpoch(), Before + 2);
		});

		It("Records a rebuild of a live widget and skips designer previews", [this]()
		{
			const FString ProbeName = MakeProbeName(TEXT("Rebuilt"));
			UUMGEditorTestLifetimeWidget* Widget = NewObject<UUMGEditorTestLifetimeWidget>(GetTransientPackage(), FName(*ProbeName));
			UE::UMG::FDebugging::BroadcastUserWidgetRebuilt(Widget);

			TArray<FUMGWidgetLifetimeEvent> Events = UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("Rebuilt"));
			TestEqual(TEXT("One Rebuilt event"), Events.Num(), 1);
			if (Events.Num() == 1)
			{
				TestTrue(TEXT("Typed Rebuilt"), Events[0].EventType == EUMGWidgetLifetimeEventType::Rebuilt);
				TestTrue(TEXT("No detail for a rebuild"), Events[0].Detail.IsEmpty());
			}

			Widget->SetDesignerFlags(EWidgetDesignFlags::Designing);
			UE::UMG::FDebugging::BroadcastUserWidgetRebuilt(Widget);
			TestEqual(TEXT("Designer preview rebuilds are not recorded"), UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("Rebuilt")).Num(), 1);
		});

#if WITH_SLATE_DEBUGGING
		It("Records root invalidations only when recording opted in", [this]()
		{
			const FString ProbeName = MakeProbeName(TEXT("Invalidate"));
			UUMGEditorTestLifetimeWidget* Widget = NewObject<UUMGEditorTestLifetimeWidget>(GetTransientPackage(), FName(*ProbeName));
			// Builds the SObjectWidget root the recorder maps back to its user widget.
			const TSharedRef<SWidget> Root = Widget->TakeWidget();

			FSlateDebugging::WidgetInvalidateEvent.Broadcast(FSlateDebuggingInvalidateArgs(&Root.Get(), nullptr, EInvalidateWidgetReason::Layout));
			TestEqual(TEXT("Default recording ignores invalidations"), UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("Invalidated")).Num(), 0);

			UUMGDebuggerSubsystem::Get()->StartWidgetLifetimeLogging(FWidgetLifetimeRecorder::DefaultBufferSize, /*bCaptureInvalidations*/ true);
			TestTrue(TEXT("Status reports invalidation capture"), UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeLogStatus().bCapturingInvalidations);

			FSlateDebugging::WidgetInvalidateEvent.Broadcast(FSlateDebuggingInvalidateArgs(&Root.Get(), &Root.Get(), EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Paint));
			TArray<FUMGWidgetLifetimeEvent> Events = UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("Invalidated"));
			TestEqual(TEXT("One Invalidated event"), Events.Num(), 1);
			if (Events.Num() == 1)
			{
				TestTrue(TEXT("Detail names the reasons"), Events[0].Detail.Contains(TEXT("Layout")) && Events[0].Detail.Contains(TEXT("Paint")));
				TestTrue(TEXT("Detail names the investigator"), Events[0].Detail.Contains(TEXT("SObjectWidget")));
				TestEqual(TEXT("Same widget"), Events[0].WidgetName, ProbeName);
			}

			// A child Slate widget's invalidation is not attributed to the user widget.
			const TSharedRef<SWidget> Child = SNew(SSpacer);
			FSlateDebugging::WidgetInvalidateEvent.Broadcast(FSlateDebuggingInvalidateArgs(&Child.Get(), nullptr, EInvalidateWidgetReason::Paint));
			TestEqual(TEXT("Only the root counts"), UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("Invalidated")).Num(), 1);
		});
#endif

		It("Records the owning player and filters by it", [this]()
		{
			const FString ProbeName = MakeProbeName(TEXT("Player"));
			UUMGEditorTestLifetimeWidget* Widget = MakeShownProbe(ProbeName);
			TestNotNull(TEXT("Widget constructed"), Widget);

			TArray<FUMGWidgetLifetimeEvent> Events = UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName);
			TestEqual(TEXT("One event"), Events.Num(), 1);
			if (Events.Num() == 1)
			{
				TestEqual(TEXT("No owning player"), Events[0].PlayerIndex, static_cast<int32>(INDEX_NONE));
				TestEqual(TEXT("No platform user"), Events[0].PlatformUserId, static_cast<int32>(INDEX_NONE));
				TestEqual(TEXT("Transient package is not a PIE world"), Events[0].PIEInstance, static_cast<int32>(INDEX_NONE));
			}

			TestEqual(TEXT("All players includes widgets without one"), UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT(""), 100, -1).Num(), 1);
			TestEqual(TEXT("A specific player excludes widgets without one"), UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT(""), 100, 0).Num(), 0);
		});

		It("Accepts every event type name in the filter", [this]()
		{
			const FString ProbeName = MakeProbeName(TEXT("TypeNames"));
			UUMGEditorTestLifetimeWidget* Widget = MakeShownProbe(ProbeName);
			UE::UMG::FDebugging::BroadcastUserWidgetRebuilt(Widget);
			SimulateLeavingHierarchy(Widget);

			TestEqual(TEXT("Constructed"), UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("Constructed")).Num(), 1);
			TestEqual(TEXT("rebuilt (any case)"), UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("rebuilt")).Num(), 1);
			TestEqual(TEXT("DESTRUCTED (any case)"), UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("DESTRUCTED")).Num(), 1);
			TestEqual(TEXT("Invalidated is a valid filter with no rows"), UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName, TEXT(""), TEXT("Invalidated")).Num(), 0);
			TestEqual(TEXT("Empty matches all three"), UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeEvents(ProbeName).Num(), 3);
		});

		It("Rejects a buffer size outside the documented range", [this]()
		{
			UUMGDebuggerSubsystem::Get()->StopWidgetLifetimeLogging();

			// RaiseScriptError fires through Blueprint VM (visible to AI), not in direct C++ calls
			UUMGDebuggerSubsystem::Get()->StartWidgetLifetimeLogging(FWidgetLifetimeRecorder::MinBufferSize - 1);
			TestFalse(TEXT("Below the minimum is not recording"), UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeLogStatus().bRecording);

			UUMGDebuggerSubsystem::Get()->StartWidgetLifetimeLogging(FWidgetLifetimeRecorder::MaxBufferSize + 1);
			TestFalse(TEXT("Above the maximum is not recording"), UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeLogStatus().bRecording);

			UUMGDebuggerSubsystem::Get()->StartWidgetLifetimeLogging(FWidgetLifetimeRecorder::MinBufferSize);
			TestTrue(TEXT("The minimum itself is accepted"), UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeLogStatus().bRecording);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
