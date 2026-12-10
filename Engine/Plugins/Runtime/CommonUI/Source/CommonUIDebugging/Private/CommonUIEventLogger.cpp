// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CommonUIEventLogger.h"
#include "Algo/Reverse.h"
#include "CommonActivatableWidget.h"
#include "CommonInputSubsystem.h"
#include "CommonUIQuery.h"
#include "Editor.h" // GEditor
#include "Editor/EditorEngineDelegates.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "HAL/PlatformStackWalk.h"
#include "Input/CommonUIActionRouterBase.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/CommonActivatableWidgetContainer.h"

namespace CommonUIEventLoggerPrivate
{
	// Live objects (routers, input subsystems, containers) appear whenever a player joins or a
	// widget tree is built, which can be long after logging started. Re-sweeping is far simpler
	// than hooking every creation path, and at this rate it costs nothing measurable.
	static constexpr float SubscriptionRefreshSeconds = 0.25f;

	static constexpr int32 CallstackDepth = 24;
}

FCommonUIEventLogger& FCommonUIEventLogger::Get()
{
	static FCommonUIEventLogger Instance;
	return Instance;
}

void FCommonUIEventLogger::Start(const FCommonUIEventLoggerConfig& InConfig)
{
	check(IsInGameThread());
	Stop();

	Config = InConfig;
	Config.BufferSize = FMath::Max(1, Config.BufferSize);

	Buffer.Empty(Config.BufferSize);
	DroppedCount = 0;
	NextSeq = 0;
	++Epoch;

	AnyActivationHandle = UCommonActivatableWidget::OnAnyActivationChanged.AddRaw(this, &FCommonUIEventLogger::HandleAnyActivationChanged);
	RebuildingHandle = UCommonActivatableWidget::OnRebuilding.AddRaw(this, &FCommonUIEventLogger::HandleWidgetRebuilding);
	FocusRedirectedHandle = UCommonUIActionRouterBase::OnAnyFocusRedirected.AddRaw(this, &FCommonUIEventLogger::HandleFocusRedirected);

	if (GEditor)
	{
		// The ticker alone would miss the first frames of a new session, which is exactly where
		// startup activation order matters most.
		PostPIEStartedHandle = UE::Editor::PIE::OnPostStarted.AddRaw(this, &FCommonUIEventLogger::HandlePostPIEStarted);
		EndPIEHandle = UE::Editor::PIE::OnEnd.AddRaw(this, &FCommonUIEventLogger::HandleEndPIE);
	}

	RefreshTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateRaw(this, &FCommonUIEventLogger::RefreshSubscriptions),
		CommonUIEventLoggerPrivate::SubscriptionRefreshSeconds);

	bLogging = true;
	SubscribeInstances();
}

void FCommonUIEventLogger::Stop()
{
	check(IsInGameThread());
	if (!bLogging)
	{
		return;
	}

	UCommonActivatableWidget::OnAnyActivationChanged.Remove(AnyActivationHandle);
	AnyActivationHandle.Reset();
	UCommonActivatableWidget::OnRebuilding.Remove(RebuildingHandle);
	RebuildingHandle.Reset();
	UCommonUIActionRouterBase::OnAnyFocusRedirected.Remove(FocusRedirectedHandle);
	FocusRedirectedHandle.Reset();

	UE::Editor::PIE::OnPostStarted.Remove(PostPIEStartedHandle);
	PostPIEStartedHandle.Reset();
	UE::Editor::PIE::OnEnd.Remove(EndPIEHandle);
	EndPIEHandle.Reset();

	if (RefreshTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(RefreshTickerHandle);
		RefreshTickerHandle.Reset();
	}

	UnsubscribeAllInstances();
	bLogging = false;
}

void FCommonUIEventLogger::Clear()
{
	check(IsInGameThread());
	Buffer.Reset();
	DroppedCount = 0;
	NextSeq = 0;
	++Epoch;
}

FCommonUIEventLoggerStatus FCommonUIEventLogger::GetStatus() const
{
	FCommonUIEventLoggerStatus Status;
	Status.bLogging = bLogging;
	Status.EventCount = Buffer.Num();
	Status.DroppedCount = DroppedCount;
	Status.SubscribedPlayerCount = RouterSubscriptions.Num();

	// Read in place rather than copied out: a viewer binds this as a Slate attribute, so it is
	// re-evaluated every frame the log tab is open, and the buffer holds up to a million
	// string-carrying events.
	if (!Buffer.IsEmpty())
	{
		Status.FirstTimeSeconds = Buffer.First().TimeSeconds;
		Status.LastTimeSeconds = Buffer.Last().TimeSeconds;
	}
	return Status;
}

void FCommonUIEventLogger::GetEventsNewestFirst(TArray<FCommonUIEvent>& Out) const
{
	GetEventsOldestFirst(Out);
	Algo::Reverse(Out);
}

void FCommonUIEventLogger::GetEventsOldestFirst(TArray<FCommonUIEvent>& Out) const
{
	Out.Reset(Buffer.Num());
	for (const FCommonUIEvent& Event : Buffer)
	{
		Out.Add(Event);
	}
}

void FCommonUIEventLogger::GetEventsAfterSeq(int64 AfterSeq, TArray<FCommonUIEvent>& Out) const
{
	const int32 First = FindFirstIndexAfterSeq(AfterSeq);
	Out.Reset(Buffer.Num() - First);
	for (int32 Index = First; Index < Buffer.Num(); ++Index)
	{
		Out.Add(Buffer[Index]);
	}
}

bool FCommonUIEventLogger::TryGetEventBySeq(int64 Seq, FCommonUIEvent& OutEvent) const
{
	const int32 Index = FindFirstIndexAfterSeq(Seq - 1);
	if (Index >= Buffer.Num())
	{
		return false;
	}

	// The bisection lands on the first event at or past Seq, which is only the one asked for when the
	// sequence number was actually logged rather than dropped by a capture filter.
	const FCommonUIEvent& Candidate = Buffer[Index];
	if (Candidate.Seq != Seq)
	{
		return false;
	}

	OutEvent = Candidate;
	return true;
}

int32 FCommonUIEventLogger::FindFirstIndexAfterSeq(int64 AfterSeq) const
{
	int32 Low = 0;
	int32 High = Buffer.Num();
	while (Low < High)
	{
		const int32 Mid = Low + (High - Low) / 2;
		if (Buffer[Mid].Seq > AfterSeq)
		{
			High = Mid;
		}
		else
		{
			Low = Mid + 1;
		}
	}
	return Low;
}

FCommonUIEvent FCommonUIEventLogger::BeginEvent(ECommonUIDebuggingEventType Type, const ULocalPlayer* LocalPlayer)
{
	// Everything here goes through the player rather than its session index. Events arrive from delegates
	// that can fire while a player is being removed, when the flattened session array is mid-shuffle, and
	// a retained event outlives the arrangement its index was taken from either way.
	FCommonUIEvent Event;
	Event.Seq = NextSeq++;
	Event.FrameCounter = (int64)GFrameCounter;
	Event.TimeSeconds = FPlatformTime::Seconds();
	Event.PlayerId = CommonUIQuery::MakePlayerId(LocalPlayer);
	Event.EventType = Type;
	Event.LeafmostWidgetClass = CommonUIQuery::GetLeafmostWidgetClass(LocalPlayer);
	return Event;
}

void FCommonUIEventLogger::AddEvent(FCommonUIEvent&& Event)
{
	check(IsInGameThread());

	if (!Buffer.IsEmpty() && Buffer.Num() >= Config.BufferSize)
	{
		Buffer.PopFront();
		++DroppedCount;
	}
	Buffer.Add(MoveTemp(Event));
}

void FCommonUIEventLogger::HandleAnyActivationChanged(UCommonActivatableWidget& Widget, bool bIsActivated)
{
	// Any PIE world: the hook is process-global, so in a multi-client session it fires for every
	// client, and each of them is a world this event logger is meant to cover.
	const UWorld* WidgetWorld = Widget.GetWorld();
	if (!bLogging || !WidgetWorld || !WidgetWorld->IsPlayInEditor())
	{
		return;
	}

	FCommonUIEvent Event = BeginEvent(
		bIsActivated ? ECommonUIDebuggingEventType::Activated : ECommonUIDebuggingEventType::Deactivated,
		Widget.GetOwningLocalPlayer());
	Event.WidgetName = Widget.GetName();
	Event.WidgetClass = Widget.GetClass()->GetName();

	if (Config.bCaptureCallstacks)
	{
		// Unwind only; symbolication happens lazily at query time for the few events inspected.
		uint64 Addresses[CommonUIEventLoggerPrivate::CallstackDepth] = { 0 };
		const uint32 Depth = FPlatformStackWalk::CaptureStackBackTrace(Addresses, CommonUIEventLoggerPrivate::CallstackDepth);
		Event.CallstackAddrs.Reserve(Depth);
		for (uint32 Index = 0; Index < Depth; ++Index)
		{
			if (Addresses[Index] != 0)
			{
				Event.CallstackAddrs.Add(Addresses[Index]);
			}
		}
	}

	AddEvent(MoveTemp(Event));
}

void FCommonUIEventLogger::HandleWidgetRebuilding(UCommonActivatableWidget& Widget)
{
	const UWorld* WidgetWorld = Widget.GetWorld();
	if (!bLogging || !WidgetWorld || !WidgetWorld->IsPlayInEditor())
	{
		return;
	}

	FCommonUIEvent Event = BeginEvent(ECommonUIDebuggingEventType::WidgetRebuilt, Widget.GetOwningLocalPlayer());
	Event.WidgetName = Widget.GetName();
	Event.WidgetClass = Widget.GetClass()->GetName();
	AddEvent(MoveTemp(Event));
}

void FCommonUIEventLogger::HandleInputModeChanged(ECommonInputMode NewMode, TWeakObjectPtr<ULocalPlayer> LocalPlayer)
{
	if (!bLogging)
	{
		return;
	}

	FCommonUIEvent Event = BeginEvent(ECommonUIDebuggingEventType::InputModeChanged, LocalPlayer.Get());
	Event.Payload = CommonUIQuery::InputModeToString(NewMode);
	AddEvent(MoveTemp(Event));
}

void FCommonUIEventLogger::HandleInputConfigChanged(const FUIInputConfig NewConfig, TWeakObjectPtr<ULocalPlayer> LocalPlayer)
{
	if (!bLogging)
	{
		return;
	}

	FCommonUIEvent Event = BeginEvent(ECommonUIDebuggingEventType::InputConfigChanged, LocalPlayer.Get());
	Event.Payload = NewConfig.ToString();
	AddEvent(MoveTemp(Event));
}

void FCommonUIEventLogger::HandleInputMethodChanged(ECommonInputType NewInputType, TWeakObjectPtr<ULocalPlayer> LocalPlayer)
{
	if (!bLogging)
	{
		return;
	}

	FCommonUIEvent Event = BeginEvent(ECommonUIDebuggingEventType::InputMethodChanged, LocalPlayer.Get());
	Event.Payload = CommonUIQuery::InputTypeToString(NewInputType);
	AddEvent(MoveTemp(Event));
}

void FCommonUIEventLogger::HandleDisplayedWidgetChanged(UCommonActivatableWidget* DisplayedWidget, TWeakObjectPtr<UCommonActivatableWidgetContainerBase> Container)
{
	if (!bLogging)
	{
		return;
	}

	const UCommonActivatableWidgetContainerBase* ContainerPtr = Container.Get();
	FCommonUIEvent Event = BeginEvent(ECommonUIDebuggingEventType::DisplayedWidgetChanged,
		ContainerPtr ? ContainerPtr->GetOwningLocalPlayer() : nullptr);
	if (ContainerPtr)
	{
		Event.WidgetName = ContainerPtr->GetName();
		Event.WidgetClass = ContainerPtr->GetClass()->GetName();
	}
	Event.Payload = DisplayedWidget
		? FString::Printf(TEXT("%s (%s)"), *DisplayedWidget->GetName(), *DisplayedWidget->GetClass()->GetName())
		: TEXT("None");
	AddEvent(MoveTemp(Event));
}

void FCommonUIEventLogger::HandleTransitioningChanged(UCommonActivatableWidgetContainerBase* Container, bool bIsTransitioning)
{
	if (!bLogging)
	{
		return;
	}

	FCommonUIEvent Event = BeginEvent(ECommonUIDebuggingEventType::TransitioningChanged,
		Container ? Container->GetOwningLocalPlayer() : nullptr);
	if (Container)
	{
		Event.WidgetName = Container->GetName();
		Event.WidgetClass = Container->GetClass()->GetName();
	}
	Event.Payload = bIsTransitioning ? TEXT("true") : TEXT("false");
	AddEvent(MoveTemp(Event));
}

void FCommonUIEventLogger::HandleFocusRedirected(const FCommonUIFocusRedirect& Redirect)
{
	if (!bLogging)
	{
		return;
	}

	FCommonUIEvent Event = BeginEvent(ECommonUIDebuggingEventType::FocusRedirected, Redirect.LocalPlayer.Get());
	Event.WidgetName = Redirect.LeafmostWidgetName;
	Event.WidgetClass = Redirect.LeafmostWidgetClass;

	// "None" rather than an empty side, so a redirect that fired with nothing focused is
	// distinguishable from one whose previous target simply failed to resolve a name.
	const FString From = Redirect.PreviousFocusName.IsEmpty() ? TEXT("None") : Redirect.PreviousFocusName;
	FString To = Redirect.NewFocusName.IsEmpty() ? TEXT("None") : Redirect.NewFocusName;
	if (!Redirect.NewFocusUMGName.IsEmpty())
	{
		To = FString::Printf(TEXT("%s [%s]"), *To, *Redirect.NewFocusUMGName);
	}

	// An arrow onto the same widget reads as a move that achieved nothing, which is the opposite of
	// what this reason means: CommonUI ran, found focus already acceptable, and deliberately left it.
	const bool bFocusStayedPut = Redirect.Reason == ECommonUIFocusRedirectReason::SelfSetFocusAccepted;
	Event.Payload = bFocusStayedPut
		? FString::Printf(TEXT("%s (kept - %s)"), *To, CommonUIQuery::FocusRedirectReasonToString(Redirect.Reason))
		: FString::Printf(TEXT("%s -> %s (%s)"), *From, *To, CommonUIQuery::FocusRedirectReasonToString(Redirect.Reason));
	AddEvent(MoveTemp(Event));
}

bool FCommonUIEventLogger::RefreshSubscriptions(float DeltaTime)
{
	if (!bLogging)
	{
		return false;
	}
	SubscribeInstances();
	return true;
}

void FCommonUIEventLogger::SubscribeInstances()
{
	check(IsInGameThread());

	// Handles on dead objects need no removal - the delegate died with the object - so pruning
	// stale keys is only about keeping the maps (and SubscribedPlayerCount) honest.
	for (auto RouterIterator = RouterSubscriptions.CreateIterator(); RouterIterator; ++RouterIterator)
	{
		if (!RouterIterator.Key().IsValid())
		{
			RouterIterator.RemoveCurrent();
		}
	}
	for (auto InputIterator = InputSubsystemSubscriptions.CreateIterator(); InputIterator; ++InputIterator)
	{
		if (!InputIterator.Key().IsValid())
		{
			InputIterator.RemoveCurrent();
		}
	}
	for (auto ContainerIterator = ContainerSubscriptions.CreateIterator(); ContainerIterator; ++ContainerIterator)
	{
		if (!ContainerIterator.Key().IsValid())
		{
			ContainerIterator.RemoveCurrent();
		}
	}

	/* Every player in the session rather than every player of one world. ResolvePIEWorld returns a
	   single client, and in the editor it is whichever client is currently ticking, so subscribing
	   through it covered one arbitrary client and left the rest with no input-mode, input-config,
	   input-method or container events at all. */
	TArray<ULocalPlayer*> LocalPlayers;
	CommonUIQuery::GatherSessionLocalPlayers(LocalPlayers);
	if (LocalPlayers.Num() == 0)
	{
		return;
	}

	for (ULocalPlayer* LocalPlayer : LocalPlayers)
	{
		/* The player rather than its session-wide index: that index is positional over the live PIE
		   worlds, so tearing down an earlier client mid-session shifts every later player down one
		   while these subscriptions stay bound. Resolving from the player when the event fires keeps
		   the attribution right, the same way HandleFocusRedirected does. */
		const TWeakObjectPtr<ULocalPlayer> WeakLocalPlayer(LocalPlayer);

		if (UCommonUIActionRouterBase* Router = LocalPlayer->GetSubsystem<UCommonUIActionRouterBase>())
		{
			if (!RouterSubscriptions.Contains(Router))
			{
				FRouterSubscription& Subscription = RouterSubscriptions.Add(Router);
				Subscription.InputModeHandle = Router->OnActiveInputModeChanged().AddRaw(this, &FCommonUIEventLogger::HandleInputModeChanged, WeakLocalPlayer);
				Subscription.InputConfigHandle = Router->OnActiveInputConfigChanged().AddRaw(this, &FCommonUIEventLogger::HandleInputConfigChanged, WeakLocalPlayer);
			}
		}

		if (UCommonInputSubsystem* InputSubsystem = LocalPlayer->GetSubsystem<UCommonInputSubsystem>())
		{
			if (!InputSubsystemSubscriptions.Contains(InputSubsystem))
			{
				FInputSubsystemSubscription& Subscription = InputSubsystemSubscriptions.Add(InputSubsystem);
				Subscription.InputMethodHandle = InputSubsystem->OnInputMethodChangedNative.AddRaw(this, &FCommonUIEventLogger::HandleInputMethodChanged, WeakLocalPlayer);
			}
		}
	}

	for (TObjectIterator<UCommonActivatableWidgetContainerBase> ContainerIterator; ContainerIterator; ++ContainerIterator)
	{
		UCommonActivatableWidgetContainerBase* Container = *ContainerIterator;
		const UWorld* ContainerWorld = IsValid(Container) ? Container->GetWorld() : nullptr;
		if (!ContainerWorld || !ContainerWorld->IsPlayInEditor() || ContainerSubscriptions.Contains(Container))
		{
			continue;
		}

		FContainerSubscription& Subscription = ContainerSubscriptions.Add(Container);
		Subscription.DisplayedWidgetHandle = Container->OnDisplayedWidgetChanged().AddRaw(
			this, &FCommonUIEventLogger::HandleDisplayedWidgetChanged, TWeakObjectPtr<UCommonActivatableWidgetContainerBase>(Container));
		Subscription.TransitioningHandle = Container->OnTransitioningChanged.AddRaw(this, &FCommonUIEventLogger::HandleTransitioningChanged);
	}
}

void FCommonUIEventLogger::UnsubscribeAllInstances()
{
	for (const TPair<TWeakObjectPtr<UCommonUIActionRouterBase>, FRouterSubscription>& Pair : RouterSubscriptions)
	{
		if (UCommonUIActionRouterBase* Router = Pair.Key.Get())
		{
			Router->OnActiveInputModeChanged().Remove(Pair.Value.InputModeHandle);
			Router->OnActiveInputConfigChanged().Remove(Pair.Value.InputConfigHandle);
		}
	}
	RouterSubscriptions.Reset();

	for (const TPair<TWeakObjectPtr<UCommonInputSubsystem>, FInputSubsystemSubscription>& Pair : InputSubsystemSubscriptions)
	{
		if (UCommonInputSubsystem* InputSubsystem = Pair.Key.Get())
		{
			InputSubsystem->OnInputMethodChangedNative.Remove(Pair.Value.InputMethodHandle);
		}
	}
	InputSubsystemSubscriptions.Reset();

	for (const TPair<TWeakObjectPtr<UCommonActivatableWidgetContainerBase>, FContainerSubscription>& Pair : ContainerSubscriptions)
	{
		if (UCommonActivatableWidgetContainerBase* Container = Pair.Key.Get())
		{
			Container->OnDisplayedWidgetChanged().Remove(Pair.Value.DisplayedWidgetHandle);
			Container->OnTransitioningChanged.Remove(Pair.Value.TransitioningHandle);
		}
	}
	ContainerSubscriptions.Reset();
}

void FCommonUIEventLogger::HandlePostPIEStarted(bool bIsSimulating)
{
	if (bLogging)
	{
		SubscribeInstances();
	}
}

void FCommonUIEventLogger::HandleEndPIE(bool bIsSimulating)
{
	// Logged events are plain strings, so the buffer stays queryable after the session that
	// produced it ends. Only the live subscriptions go; the static hooks stay bound so a new
	// session is logged without the caller restarting the event logger.
	UnsubscribeAllInstances();
}
