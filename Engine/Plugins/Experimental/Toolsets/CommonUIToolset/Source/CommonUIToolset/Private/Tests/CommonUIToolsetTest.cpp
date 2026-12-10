// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#include "CommonActivatableWidget.h"
#include "CommonUIDebuggingTypes.h"
#include "CommonUIEventLogger.h"
#include "CommonUIQuery.h"
#include "CommonUISymbolication.h"
#include "CommonUIToolset.h"
#include "CommonUITreeVisualizer.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace CommonUIToolsetTest
{
	const auto Flags =
		EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::ProductFilter |
		EAutomationTestFlags::CriticalPriority;
}

BEGIN_DEFINE_SPEC(FCommonUIToolsetSpec, "AIAssistant.Toolsets.CommonUIToolset", CommonUIToolsetTest::Flags)

	// Fixture widgets are reachable only from here, so without a strong reference a GC between
	// creating one and asserting on it would collect it.
	TArray<TStrongObjectPtr<UCommonActivatableWidget>> Widgets;

	// Set only for the tests that need the event logger's world filter to accept their fixtures.
	UWorld* FixtureWorld = nullptr;

	/**
	 * A bare activatable widget the event logger accepts as belonging to the inspected world.
	 *
	 * The event logger ignores widgets whose GetWorld() differs from the resolved PIE world.
	 * UCommonUserWidget::GetWorld() falls back to GWorld - the editor world - when the outer chain
	 * yields nothing, so a widget outered to the transient package reports the wrong world rather
	 * than none, and is filtered out. Outering to the fixture world when there is one is what makes
	 * the widget visible to the event logger.
	 */
	UCommonActivatableWidget* MakeWidget(const FString& Name)
	{
		UObject* Outer = FixtureWorld ? (UObject*)FixtureWorld : GetTransientPackage();
		UCommonActivatableWidget* Widget = NewObject<UCommonActivatableWidget>(Outer, FName(*Name));
		Widgets.Add(TStrongObjectPtr<UCommonActivatableWidget>(Widget));
		return Widget;
	}

	/**
	 * Stands up a PIE-typed world that CommonUIQuery::ResolvePIEWorld finds, so the event logger's
	 * world filter can be exercised without launching an actual PIE session.
	 *
	 * Registered with the engine (rather than a bare UWorld::CreateWorld) because resolution walks
	 * GEngine's world contexts looking for the PIE one. The world does not tick and has no game
	 * instance; the event logger tolerates that, and none of these tests need players or routers.
	 */
	void CreateFixtureWorld()
	{
		FixtureWorld = UWorld::CreateWorld(EWorldType::PIE, /*bInformEngineOfWorld=*/false, FName(*UniqueName(TEXT("CommonUIToolsetFixtureWorld"))));
		FixtureWorld->SetShouldTick(false);
		GEngine->CreateNewWorldContext(EWorldType::PIE).SetCurrentWorld(FixtureWorld);
	}

	void DestroyFixtureWorld()
	{
		if (!FixtureWorld)
		{
			return;
		}

		GEngine->DestroyWorldContext(FixtureWorld);
		FixtureWorld->DestroyWorld(/*bBroadcastWorldDestroyedEvent=*/false);
		FixtureWorld = nullptr;
	}

	// The event logger and the widget iterator see every activatable widget alive in the editor, so
	// assertions have to address this test's own widgets by a name nothing else can collide with.
	static FString UniqueName(const TCHAR* Prefix)
	{
		return FString::Printf(TEXT("%s_%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	}

	// Runs Body within a scope where UKismetSystemLibrary::RaiseScriptError is captured, and returns
	// the raised message (empty if none).
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	// The no-session error paths cannot be asserted while a session is running.
	static bool IsPIERunning()
	{
		return CommonUIQuery::ResolvePIEGameInstance() != nullptr;
	}

	static const FCommonUIEvent* FindEvent(const TArray<FCommonUIEvent>& Events, const FString& WidgetName, ECommonUIDebuggingEventType Type)
	{
		return Events.FindByPredicate([&WidgetName, Type](const FCommonUIEvent& Event)
		{
			return Event.EventType == Type && Event.WidgetName == WidgetName;
		});
	}

END_DEFINE_SPEC(FCommonUIToolsetSpec)

void FCommonUIToolsetSpec::Define()
{
	AfterEach([this]()
	{
		FCommonUIEventLogger::Get().Stop();
		FCommonUIEventLogger::Get().Clear();
		// The widgets are outered to the fixture world, so they go first.
		Widgets.Reset();
		DestroyFixtureWorld();
	});

	Describe(TEXT("EventLogger"), [this]()
	{
		// The event logger only logs widgets belonging to the resolved PIE world, so these tests need
		// one to exist and to own their fixtures.
		BeforeEach([this]()
		{
			CreateFixtureWorld();
		});

		It(TEXT("logs activation and deactivation with the widget name and class"), [this]()
		{
			const FString Name = UniqueName(TEXT("LoggedWidget"));
			UCommonActivatableWidget* Widget = MakeWidget(Name);

			UCommonUIToolset::StartEventLogging();
			Widget->ActivateWidget();
			Widget->DeactivateWidget();
			UCommonUIToolset::StopEventLogging();

			TArray<FCommonUIEvent> Events;
			FCommonUIEventLogger::Get().GetEventsOldestFirst(Events);

			const FCommonUIEvent* Activated = FindEvent(Events, Name, ECommonUIDebuggingEventType::Activated);
			const FCommonUIEvent* Deactivated = FindEvent(Events, Name, ECommonUIDebuggingEventType::Deactivated);
			if (TestNotNull(TEXT("Activation logged"), Activated) && TestNotNull(TEXT("Deactivation logged"), Deactivated))
			{
				TestEqual(TEXT("Widget class logged"), Activated->WidgetClass, UCommonActivatableWidget::StaticClass()->GetName());
				TestTrue(TEXT("Activation precedes deactivation"), Activated->Seq < Deactivated->Seq);
				TestEqual(TEXT("No callstack captured by default"), Activated->CallstackAddrs.Num(), 0);
			}
		});

		It(TEXT("ignores events broadcast while not logging"), [this]()
		{
			const FString Name = UniqueName(TEXT("UnloggedWidget"));
			UCommonActivatableWidget* Widget = MakeWidget(Name);

			Widget->ActivateWidget();

			TArray<FCommonUIEvent> Events;
			FCommonUIEventLogger::Get().GetEventsOldestFirst(Events);
			TestNull(TEXT("Nothing logged before Start"), FindEvent(Events, Name, ECommonUIDebuggingEventType::Activated));
		});

		It(TEXT("logs widget rebuilds"), [this]()
		{
			const FString Name = UniqueName(TEXT("RebuiltWidget"));
			UCommonActivatableWidget* Widget = MakeWidget(Name);

			UCommonUIToolset::StartEventLogging();
			UCommonActivatableWidget::OnRebuilding.Broadcast(*Widget);
			UCommonUIToolset::StopEventLogging();

			TArray<FCommonUIEvent> Events;
			FCommonUIEventLogger::Get().GetEventsOldestFirst(Events);
			TestNotNull(TEXT("Rebuild logged"), FindEvent(Events, Name, ECommonUIDebuggingEventType::WidgetRebuilt));
		});

		It(TEXT("captures raw callstack addresses and defers symbolication to query time"), [this]()
		{
			const FString Name = UniqueName(TEXT("CallstackWidget"));
			UCommonActivatableWidget* Widget = MakeWidget(Name);

			UCommonUIToolset::StartEventLogging(/*bCaptureCallstacks=*/true);
			Widget->ActivateWidget();
			UCommonUIToolset::StopEventLogging();

			TArray<FCommonUIEvent> Events;
			FCommonUIEventLogger::Get().GetEventsOldestFirst(Events);
			const FCommonUIEvent* Logged = FindEvent(Events, Name, ECommonUIDebuggingEventType::Activated);
			if (TestNotNull(TEXT("Activation logged"), Logged))
			{
				TestTrue(TEXT("Callstack addresses captured"), Logged->CallstackAddrs.Num() > 0);
				TestEqual(TEXT("Names not resolved at capture time"), Logged->Callstack.Num(), 0);

				FCommonUIEvent Symbolicated = *Logged;
				CommonUISymbolication::SymbolicateInPlace(Symbolicated);
				TestTrue(TEXT("Symbolication resolves frame names"), Symbolicated.Callstack.Num() > 0);
			}

			const TArray<FCommonUIEvent> Queried =
				UCommonUIToolset::GetLoggedEvents(Name, TEXT(""), -1, 50, /*bIncludeCallstacks=*/true);
			if (TestEqual(TEXT("One event matches the widget name"), Queried.Num(), 1))
			{
				TestTrue(TEXT("Query symbolicates when asked"), Queried[0].Callstack.Num() > 0);
			}

			const TArray<FCommonUIEvent> WithoutCallstacks =
				UCommonUIToolset::GetLoggedEvents(Name, TEXT(""), -1, 50, /*bIncludeCallstacks=*/false);
			if (TestEqual(TEXT("One event matches the widget name"), WithoutCallstacks.Num(), 1))
			{
				TestEqual(TEXT("Query omits callstacks when not asked"), WithoutCallstacks[0].Callstack.Num(), 0);
			}
		});

		It(TEXT("reports status and clears the buffer on restart"), [this]()
		{
			UCommonActivatableWidget* Widget = MakeWidget(UniqueName(TEXT("StatusWidget")));

			UCommonUIToolset::StartEventLogging();
			Widget->ActivateWidget();

			const FCommonUIEventLoggerStatus Status = UCommonUIToolset::GetEventLoggingStatus();
			TestTrue(TEXT("Status reports logging"), Status.bLogging);
			TestTrue(TEXT("Status counts the event"), Status.EventCount > 0);
			TestTrue(TEXT("Status reports a time span"), Status.LastTimeSeconds >= Status.FirstTimeSeconds);
			TestEqual(TEXT("Nothing dropped"), Status.DroppedCount, 0);

			UCommonUIToolset::StartEventLogging();
			TestEqual(TEXT("Restart clears the buffer"), UCommonUIToolset::GetEventLoggingStatus().EventCount, 0);

			UCommonUIToolset::StopEventLogging();
			const FCommonUIEventLoggerStatus Stopped = UCommonUIToolset::GetEventLoggingStatus();
			TestFalse(TEXT("Status reports stopped"), Stopped.bLogging);
			TestEqual(TEXT("Stop unsubscribes the players"), Stopped.SubscribedPlayerCount, 0);
		});

		It(TEXT("raises for a non-positive buffer size"), [this]()
		{
			const FString Error = CaptureError([]()
			{
				UCommonUIToolset::StartEventLogging(/*bCaptureCallstacks=*/false, /*BufferSize=*/0);
			});
			TestTrue(TEXT("Non-positive buffer size raises"), Error.Contains(TEXT("BufferSize must be at least 1")));
			TestFalse(TEXT("Logging did not start"), UCommonUIToolset::GetEventLoggingStatus().bLogging);
		});
	});

	Describe(TEXT("Event queries"), [this]()
	{
		// These drive real activations to populate the buffer, so they need the same world the
		// event logger filters on.
		BeforeEach([this]()
		{
			CreateFixtureWorld();
		});

		It(TEXT("filters by widget name, event type and count"), [this]()
		{
			const FString Kept = UniqueName(TEXT("KeptWidget"));
			const FString Other = UniqueName(TEXT("OtherWidget"));
			UCommonActivatableWidget* KeptWidget = MakeWidget(Kept);
			UCommonActivatableWidget* OtherWidget = MakeWidget(Other);

			UCommonUIToolset::StartEventLogging();
			KeptWidget->ActivateWidget();
			KeptWidget->DeactivateWidget();
			OtherWidget->ActivateWidget();
			UCommonUIToolset::StopEventLogging();

			const TArray<FCommonUIEvent> ByName = UCommonUIToolset::GetLoggedEvents(Kept);
			TestEqual(TEXT("Name filter keeps only that widget's events"), ByName.Num(), 2);

			const TArray<FCommonUIEvent> ByType = UCommonUIToolset::GetLoggedEvents(Kept, TEXT("Activated"));
			if (TestEqual(TEXT("Type filter keeps one event"), ByType.Num(), 1))
			{
				TestEqual(TEXT("Type filter keeps the activation"), ByType[0].EventType, ECommonUIDebuggingEventType::Activated);
			}

			const TArray<FCommonUIEvent> Capped = UCommonUIToolset::GetLoggedEvents(Kept, TEXT(""), -1, 1);
			if (TestEqual(TEXT("MaxCount caps the result"), Capped.Num(), 1))
			{
				TestEqual(TEXT("The newest event is kept"), Capped[0].EventType, ECommonUIDebuggingEventType::Deactivated);
			}
		});

		It(TEXT("returns the timeline oldest-first"), [this]()
		{
			const FString Name = UniqueName(TEXT("TimelineWidget"));
			UCommonActivatableWidget* Widget = MakeWidget(Name);

			UCommonUIToolset::StartEventLogging();
			Widget->ActivateWidget();
			Widget->DeactivateWidget();
			UCommonUIToolset::StopEventLogging();

			TArray<FCommonUIEvent> Entries = UCommonUIToolset::GetEventTimeline();
			Entries.RemoveAll([&Name](const FCommonUIEvent& Entry) { return Entry.WidgetName != Name; });

			if (TestEqual(TEXT("Both events in the timeline"), Entries.Num(), 2))
			{
				TestEqual(TEXT("Oldest entry first"), Entries[0].EventType, ECommonUIDebuggingEventType::Activated);
				TestEqual(TEXT("Newest entry last"), Entries[1].EventType, ECommonUIDebuggingEventType::Deactivated);
				TestTrue(TEXT("Sequence numbers ascend"), Entries[0].Seq < Entries[1].Seq);
			}
		});

		// The timeline is the digest entry point and never symbolicates, so it has to drop the frames
		// even when the event logger captured them - otherwise it reports a callstack field it never fills.
		It(TEXT("leaves callstacks out of the timeline even when they were captured"), [this]()
		{
			const FString Name = UniqueName(TEXT("TimelineCallstackWidget"));
			UCommonActivatableWidget* Widget = MakeWidget(Name);

			UCommonUIToolset::StartEventLogging(/*bCaptureCallstacks=*/true);
			Widget->ActivateWidget();
			UCommonUIToolset::StopEventLogging();

			TArray<FCommonUIEvent> Entries = UCommonUIToolset::GetEventTimeline();
			Entries.RemoveAll([&Name](const FCommonUIEvent& Entry) { return Entry.WidgetName != Name; });

			if (TestEqual(TEXT("The activation is in the timeline"), Entries.Num(), 1))
			{
				TestEqual(TEXT("No callstack frames"), Entries[0].Callstack.Num(), 0);
			}
		});

		It(TEXT("keeps the most recent entries when the timeline is capped"), [this]()
		{
			const FString Name = UniqueName(TEXT("CappedTimelineWidget"));
			UCommonActivatableWidget* Widget = MakeWidget(Name);

			UCommonUIToolset::StartEventLogging();
			Widget->ActivateWidget();
			Widget->DeactivateWidget();
			UCommonUIToolset::StopEventLogging();

			const TArray<FCommonUIEvent> Entries = UCommonUIToolset::GetEventTimeline(1);
			if (TestEqual(TEXT("MaxCount caps the timeline"), Entries.Num(), 1))
			{
				TestEqual(TEXT("The most recent entry is kept"), Entries[0].WidgetName, Name);
				TestEqual(TEXT("The most recent entry is the deactivation"), Entries[0].EventType, ECommonUIDebuggingEventType::Deactivated);
			}
		});

		It(TEXT("raises for an unknown event type filter"), [this]()
		{
			TArray<FCommonUIEvent> Events;
			const FString EventsError = CaptureError([&Events]()
			{
				Events = UCommonUIToolset::GetLoggedEvents(TEXT(""), TEXT("NotAnEventType"));
			});
			TestTrue(TEXT("Unknown filter raises"), EventsError.Contains(TEXT("Unknown EventTypeFilter")));
			TestTrue(TEXT("The error lists the accepted values"), EventsError.Contains(TEXT("Activated")));
			TestEqual(TEXT("Unknown filter yields nothing"), Events.Num(), 0);

			TArray<FCommonUIEvent> Timeline;
			const FString TimelineError = CaptureError([&Timeline]()
			{
				Timeline = UCommonUIToolset::GetEventTimeline(200, TEXT("NotAnEventType"));
			});
			TestTrue(TEXT("Unknown filter raises for the timeline too"), TimelineError.Contains(TEXT("Unknown EventTypeFilter")));
			TestEqual(TEXT("Unknown filter yields no timeline"), Timeline.Num(), 0);
		});
	});

	Describe(TEXT("Input type locks"), [this]()
	{
		It(TEXT("raises for an unknown input type before touching the session"), [this]()
		{
			const FString Error = CaptureError([]()
			{
				UCommonUIToolset::SetInputTypeLock(TEXT("Telepathy"));
			});
			TestTrue(TEXT("Unknown input type raises"), Error.Contains(TEXT("Unknown InputType 'Telepathy'")));
			TestTrue(TEXT("The error lists the accepted values"), Error.Contains(TEXT("Gamepad")));
		});

		It(TEXT("raises for an empty reason"), [this]()
		{
			const FString Error = CaptureError([]()
			{
				UCommonUIToolset::SetInputTypeLock(TEXT("Gamepad"), TEXT(""));
			});
			TestTrue(TEXT("An empty reason raises"), Error.Contains(TEXT("Reason is empty")));
		});
	});

	Describe(TEXT("No PIE session"), [this]()
	{
		It(TEXT("raises for every tool that needs a session"), [this]()
		{
			if (IsPIERunning())
			{
				AddInfo(TEXT("Skipped: a PIE session is running, so the no-session error paths are unreachable."));
				return;
			}

			const FString TreeError = CaptureError([]() { UCommonUIToolset::GetActivatableTree(); });
			TestTrue(TEXT("GetActivatableTree raises"), TreeError.Contains(TEXT("No PIE session")));

			const FString RoutingError = CaptureError([]() { UCommonUIToolset::GetInputRoutingState(); });
			TestTrue(TEXT("GetInputRoutingState raises"), RoutingError.Contains(TEXT("No PIE session")));

			const FString FocusError = CaptureError([]() { UCommonUIToolset::GetFocusState(); });
			TestTrue(TEXT("GetFocusState raises"), FocusError.Contains(TEXT("No PIE session")));

			const FString BindingsError = CaptureError([]() { UCommonUIToolset::GetActionBindings(); });
			TestTrue(TEXT("GetActionBindings raises"), BindingsError.Contains(TEXT("No PIE session")));

			const FString ActivateError = CaptureError([]() { UCommonUIToolset::ActivateWidget(TEXT("Anything")); });
			TestTrue(TEXT("ActivateWidget raises"), ActivateError.Contains(TEXT("No PIE session")));

			const FString RefreshError = CaptureError([]() { UCommonUIToolset::RefreshActiveRootFocus(); });
			TestTrue(TEXT("RefreshActiveRootFocus raises"), RefreshError.Contains(TEXT("No PIE session")));

			const FString LockError = CaptureError([]() { UCommonUIToolset::SetInputTypeLock(TEXT("Gamepad")); });
			TestTrue(TEXT("SetInputTypeLock raises"), LockError.Contains(TEXT("No PIE session")));

			const FString VisualizationError = CaptureError([]() { UCommonUIToolset::SetTreeVisualization(true); });
			TestTrue(TEXT("SetTreeVisualization raises"), VisualizationError.Contains(TEXT("No PIE session")));
		});

		It(TEXT("disables the visualization without raising"), [this]()
		{
			const FString Error = CaptureError([]() { UCommonUIToolset::SetTreeVisualization(false); });
			TestEqual(TEXT("Disabling an already-disabled overlay is silent"), Error, FString());
			TestFalse(TEXT("The overlay is disabled"), FCommonUITreeVisualizer::Get().IsEnabled());
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
