// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "CommonInputModeTypes.h"
#include "CommonInputTypeEnum.h"
#include "CommonUIDebuggingTypes.h"
#include "Containers/RingBuffer.h"
#include "Containers/Ticker.h"
#include "Input/UIActionBindingHandle.h"
#include "UObject/WeakObjectPtr.h"

#define UE_API COMMONUIDEBUGGING_API

class ULocalPlayer;
class UCommonActivatableWidget;
class UCommonActivatableWidgetContainerBase;
class UCommonInputSubsystem;
class UCommonUIActionRouterBase;
struct FCommonUIFocusRedirect;

struct FCommonUIEventLoggerConfig
{
	bool bCaptureCallstacks = false;
	int32 BufferSize = CommonUIDebuggingTypes::DefaultEventBufferSize;
};

/**
 * Logs CommonUI activation and input-routing events into a ring buffer while PIE runs.
 *
 * Game-thread only: every source below broadcasts from the game thread, so the buffer needs no
 * locking. Widget-level events come from static delegates that outlive any single PIE session;
 * per-player and per-container events come from live objects, so those subscriptions are refreshed
 * on a ticker to pick up players and containers that appear after logging started.
 */
class FCommonUIEventLogger
{
public:
	static UE_API FCommonUIEventLogger& Get();

	UE_API void Start(const FCommonUIEventLoggerConfig& InConfig);

	/** Safe to call when not logging; the buffer is kept so events remain queryable after Stop. */
	UE_API void Stop();

	bool IsLogging() const { return bLogging; }
	UE_API void Clear();

	/**
	 * The sequence number the next event will take.
	 *
	 * Climbs as events arrive and resets to 0 on Start and Clear, so a poller can detect new events
	 * without copying the buffer. Pair it with GetEpoch to tell a reset apart from a burst: because
	 * it resets, this value alone cannot - a Clear followed by enough events looks identical to a
	 * quiet session that kept logging.
	 */
	int64 GetNextSeq() const { return NextSeq; }

	/**
	 * Bumped by every Start and Clear, never reset.
	 *
	 * A poller caches this alongside the last sequence number it saw; a change means the sequence
	 * numbers it holds refer to a previous session and must be discarded. Start and Clear are
	 * reachable from the AI tools as well as any UI, so a viewer cannot assume it is the only thing
	 * driving the event logger.
	 */
	int64 GetEpoch() const { return Epoch; }

	UE_API FCommonUIEventLoggerStatus GetStatus() const;
	UE_API void GetEventsNewestFirst(TArray<FCommonUIEvent>& Out) const;
	UE_API void GetEventsOldestFirst(TArray<FCommonUIEvent>& Out) const;

	/**
	 * Retained events with Seq > AfterSeq, oldest first.
	 *
	 * For a poller that already holds everything up to AfterSeq: it copies only what it is missing,
	 * which keeps a periodic refresh proportional to the events that arrived rather than to the whole
	 * retained buffer. Pass INDEX_NONE to get everything retained.
	 */
	void GetEventsAfterSeq(int64 AfterSeq, TArray<FCommonUIEvent>& Out) const;

	/**
	 * Fetch one event by sequence number, including its unsymbolicated callstack addresses.
	 *
	 * Lets a viewer hold only the lightweight timeline rows and pull the full event on demand, so
	 * the expensive symbolication happens for the one event being inspected. Returns false if the
	 * sequence number was never logged or has since been evicted from the ring buffer.
	 */
	bool TryGetEventBySeq(int64 Seq, FCommonUIEvent& OutEvent) const;

private:
	// The trailing LocalPlayer / Container parameters are delegate payloads bound at subscribe
	// time: none of these CommonUI events identify the player or container that broadcast them,
	// and the owner may already be torn down by the time the event arrives. The payload is the
	// player itself rather than its index, because the session-wide index is positional and so
	// shifts under a live subscription whenever another client's world goes away.
	void HandleAnyActivationChanged(UCommonActivatableWidget& Widget, bool bIsActivated);
	void HandleWidgetRebuilding(UCommonActivatableWidget& Widget);
	void HandleInputModeChanged(ECommonInputMode NewMode, TWeakObjectPtr<ULocalPlayer> LocalPlayer);
	void HandleInputConfigChanged(const FUIInputConfig NewConfig, TWeakObjectPtr<ULocalPlayer> LocalPlayer);
	void HandleInputMethodChanged(ECommonInputType NewInputType, TWeakObjectPtr<ULocalPlayer> LocalPlayer);
	void HandleDisplayedWidgetChanged(UCommonActivatableWidget* DisplayedWidget, TWeakObjectPtr<UCommonActivatableWidgetContainerBase> Container);
	void HandleTransitioningChanged(UCommonActivatableWidgetContainerBase* Container, bool bIsTransitioning);
	void HandleFocusRedirected(const FCommonUIFocusRedirect& Redirect);

	bool RefreshSubscriptions(float DeltaTime);
	void SubscribeInstances();
	void UnsubscribeAllInstances();
	void HandlePostPIEStarted(bool bIsSimulating);
	void HandleEndPIE(bool bIsSimulating);

	FCommonUIEvent BeginEvent(ECommonUIDebuggingEventType Type, const ULocalPlayer* LocalPlayer);
	void AddEvent(FCommonUIEvent&& Event);

	int32 FindFirstIndexAfterSeq(int64 AfterSeq) const;

	struct FRouterSubscription
	{
		FDelegateHandle InputModeHandle;
		FDelegateHandle InputConfigHandle;
	};

	struct FInputSubsystemSubscription
	{
		FDelegateHandle InputMethodHandle;
	};

	struct FContainerSubscription
	{
		FDelegateHandle DisplayedWidgetHandle;
		FDelegateHandle TransitioningHandle;
	};

	bool bLogging = false;
	FCommonUIEventLoggerConfig Config;

	TRingBuffer<FCommonUIEvent> Buffer;

	int32 DroppedCount = 0;
	int64 NextSeq = 0;
	int64 Epoch = 0;
	FTSTicker::FDelegateHandle RefreshTickerHandle;
	FDelegateHandle AnyActivationHandle;
	FDelegateHandle RebuildingHandle;
	FDelegateHandle FocusRedirectedHandle;
	FDelegateHandle PostPIEStartedHandle;
	FDelegateHandle EndPIEHandle;
	TMap<TWeakObjectPtr<UCommonUIActionRouterBase>, FRouterSubscription> RouterSubscriptions;
	TMap<TWeakObjectPtr<UCommonInputSubsystem>, FInputSubsystemSubscription> InputSubsystemSubscriptions;
	TMap<TWeakObjectPtr<UCommonActivatableWidgetContainerBase>, FContainerSubscription> ContainerSubscriptions;
};

#undef UE_API
