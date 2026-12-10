// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CommonUIToolset.h"
#include "Algo/Reverse.h"
#include "CommonActivatableWidget.h"
#include "CommonInputSubsystem.h"
#include "CommonUIEventLogger.h"
#include "CommonUIQuery.h"
#include "CommonUISymbolication.h"
#include "CommonUITreeVisualizer.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Kismet/KismetSystemLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CommonUIToolset)

namespace CommonUIToolsetPrivate
{
	/** True when an event passes the shared WidgetNameFilter/EventTypeFilter/PlayerId tests. */
	bool EventMatchesFilters(
		const FCommonUIEvent& Event,
		const FString& WidgetNameFilter,
		const FString& EventTypeFilter,
		const FCommonUIPlayerId& PlayerId)
	{
		if (PlayerId.IsValid() && Event.PlayerId != PlayerId)
		{
			return false;
		}
		if (!EventTypeFilter.IsEmpty() && !FString(CommonUIDebuggingTypes::EventTypeName(Event.EventType)).Equals(EventTypeFilter, ESearchCase::IgnoreCase))
		{
			return false;
		}
		if (!WidgetNameFilter.IsEmpty()
			&& !Event.WidgetName.Contains(WidgetNameFilter, ESearchCase::IgnoreCase)
			&& !Event.WidgetClass.Contains(WidgetNameFilter, ESearchCase::IgnoreCase))
		{
			return false;
		}
		return true;
	}

	/**
	 * Turn a LocalPlayerIndex parameter into the id to filter the log on, raising when it names nobody.
	 * An unset OutPlayerId means every player, matching LocalPlayerIndex = -1.
	 *
	 * Comparing the index directly against retained events would mix players: the index is positional, so
	 * once someone leaves it addresses whoever shifted into their slot, while the events it was stamped on
	 * still belong to the player who held it before.
	 */
	bool ResolveEventFilterPlayer(int32 LocalPlayerIndex, FCommonUIPlayerId& OutPlayerId)
	{
		if (LocalPlayerIndex == INDEX_NONE)
		{
			return true;
		}

		OutPlayerId = CommonUIQuery::ResolvePlayerIdForIndex(LocalPlayerIndex);
		if (!OutPlayerId.IsValid())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("There is no local player %d in the session. Pass -1 to see every player's events."), LocalPlayerIndex));
			return false;
		}
		return true;
	}

	/**
	 * Validate an EventTypeFilter parameter, raising with the accepted values when it names nothing.
	 * OutTrimmedFilter is the value to compare against, so callers need not trim again.
	 */
	bool ValidateEventTypeFilter(const FString& EventTypeFilter, FString& OutTrimmedFilter)
	{
		OutTrimmedFilter = EventTypeFilter.TrimStartAndEnd();
		if (OutTrimmedFilter.IsEmpty())
		{
			return true;
		}

		ECommonUIDebuggingEventType UnusedType;
		if (!CommonUIDebuggingTypes::ParseEventType(OutTrimmedFilter, UnusedType))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Unknown EventTypeFilter '%s'. Valid values: %s."), *OutTrimmedFilter, *CommonUIDebuggingTypes::AllEventTypeNames()));
			return false;
		}
		return true;
	}
}

TArray<FCommonUITreeSnapshot> UCommonUIToolset::GetActivatableTree(int32 LocalPlayerIndex, bool bIncludeFullDump)
{
	TArray<int32> PlayerIndices;
	FString Error;
	if (!CommonUIQuery::ResolvePlayerIndices(LocalPlayerIndex, PlayerIndices, Error))
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return {};
	}

	TArray<FCommonUITreeSnapshot> Snapshots;
	for (int32 PlayerIndex : PlayerIndices)
	{
		FCommonUITreeSnapshot Snapshot = CommonUIQuery::BuildTreeSnapshot(PlayerIndex, bIncludeFullDump, Error);
		if (!Error.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(Error);
			return {};
		}
		Snapshots.Add(MoveTemp(Snapshot));
	}
	return Snapshots;
}

TArray<FCommonUIInputRoutingState> UCommonUIToolset::GetInputRoutingState(int32 LocalPlayerIndex)
{
	TArray<int32> PlayerIndices;
	FString Error;
	if (!CommonUIQuery::ResolvePlayerIndices(LocalPlayerIndex, PlayerIndices, Error))
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return {};
	}

	TArray<FCommonUIInputRoutingState> States;
	for (int32 PlayerIndex : PlayerIndices)
	{
		FCommonUIInputRoutingState State = CommonUIQuery::BuildInputRoutingState(PlayerIndex, Error);
		if (!Error.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(Error);
			return {};
		}
		States.Add(MoveTemp(State));
	}
	return States;
}

FCommonUIFocusState UCommonUIToolset::GetFocusState(int32 LocalPlayerIndex)
{
	FString Error;
	FCommonUIFocusState FocusState = CommonUIQuery::BuildFocusState(LocalPlayerIndex, Error);
	if (!Error.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return FCommonUIFocusState();
	}
	return FocusState;
}

TArray<FCommonUIActionBindingInfo> UCommonUIToolset::GetActionBindings(int32 LocalPlayerIndex)
{
	TArray<int32> PlayerIndices;
	FString Error;
	if (!CommonUIQuery::ResolvePlayerIndices(LocalPlayerIndex, PlayerIndices, Error))
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return {};
	}

	TArray<FCommonUIActionBindingInfo> Bindings;
	for (int32 PlayerIndex : PlayerIndices)
	{
		if (!CommonUIQuery::GatherActionBindings(PlayerIndex, Bindings, Error))
		{
			UKismetSystemLibrary::RaiseScriptError(Error);
			return {};
		}
	}
	return Bindings;
}

void UCommonUIToolset::StartEventLogging(bool bCaptureCallstacks, int32 BufferSize)
{
	if (BufferSize <= 0)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("BufferSize must be at least 1, got %d."), BufferSize));
		return;
	}

	if (BufferSize > CommonUIDebuggingTypes::MaxEventBufferSize)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("BufferSize can be at most %d, got %d."), CommonUIDebuggingTypes::MaxEventBufferSize, BufferSize));
		return;
	}

	FCommonUIEventLoggerConfig Config;
	Config.bCaptureCallstacks = bCaptureCallstacks;
	Config.BufferSize = BufferSize;
	FCommonUIEventLogger::Get().Start(Config);
	UE_LOGF(LogCommonUIToolset, Log, "Event logging started (buffer=%d, callstacks=%ls)",
		BufferSize, bCaptureCallstacks ? TEXT("on") : TEXT("off"));
}

void UCommonUIToolset::StopEventLogging()
{
	FCommonUIEventLogger::Get().Stop();
}

FCommonUIEventLoggerStatus UCommonUIToolset::GetEventLoggingStatus()
{
	return FCommonUIEventLogger::Get().GetStatus();
}

TArray<FCommonUIEvent> UCommonUIToolset::GetLoggedEvents(
	const FString& WidgetNameFilter,
	const FString& EventTypeFilter,
	int32 LocalPlayerIndex,
	int32 MaxCount,
	bool bIncludeCallstacks)
{
	FString TypeFilter;
	if (!CommonUIToolsetPrivate::ValidateEventTypeFilter(EventTypeFilter, TypeFilter))
	{
		return {};
	}

	FCommonUIPlayerId FilterPlayerId;
	if (!CommonUIToolsetPrivate::ResolveEventFilterPlayer(LocalPlayerIndex, FilterPlayerId))
	{
		return {};
	}

	TArray<FCommonUIEvent> All;
	FCommonUIEventLogger::Get().GetEventsNewestFirst(All);

	TArray<FCommonUIEvent> Matched;
	for (FCommonUIEvent& Event : All)
	{
		if (!CommonUIToolsetPrivate::EventMatchesFilters(Event, WidgetNameFilter, TypeFilter, FilterPlayerId))
		{
			continue;
		}

		if (bIncludeCallstacks)
		{
			CommonUISymbolication::SymbolicateInPlace(Event);
		}
		else
		{
			// Captured addresses are not reflected, so only the symbolicated names would reach the
			// caller anyway; clearing keeps a large unsymbolicated result from implying it has one.
			Event.Callstack.Reset();
		}

		Matched.Add(MoveTemp(Event));
		if (MaxCount > 0 && Matched.Num() >= MaxCount)
		{
			break;
		}
	}
	return Matched;
}

TArray<FCommonUIEvent> UCommonUIToolset::GetEventTimeline(int32 MaxCount, const FString& EventTypeFilter, int32 LocalPlayerIndex)
{
	FString TypeFilter;
	if (!CommonUIToolsetPrivate::ValidateEventTypeFilter(EventTypeFilter, TypeFilter))
	{
		return {};
	}

	FCommonUIPlayerId FilterPlayerId;
	if (!CommonUIToolsetPrivate::ResolveEventFilterPlayer(LocalPlayerIndex, FilterPlayerId))
	{
		return {};
	}

	TArray<FCommonUIEvent> All;
	FCommonUIEventLogger::Get().GetEventsNewestFirst(All);

	TArray<FCommonUIEvent> Entries;
	for (FCommonUIEvent& Event : All)
	{
		if (!CommonUIToolsetPrivate::EventMatchesFilters(Event, FString(), TypeFilter, FilterPlayerId))
		{
			continue;
		}

		// This entry point is the digest one: callstacks are never symbolicated here, so dropping the
		// unsymbolicated frames keeps the result from implying it carries any.
		Event.Callstack.Reset();

		Entries.Add(MoveTemp(Event));

		if (MaxCount > 0 && Entries.Num() >= MaxCount)
		{
			break;
		}
	}

	// MaxCount takes the most recent entries, so the truncation has to happen while the events are
	// still newest-first; only then is the kept window reversed into reading order.
	Algo::Reverse(Entries);
	return Entries;
}

void UCommonUIToolset::ActivateWidget(const FString& WidgetName, int32 LocalPlayerIndex)
{
	FString Error;
	UCommonActivatableWidget* Widget = CommonUIQuery::FindLiveActivatableWidget(
		WidgetName, LocalPlayerIndex, ECommonUIActivationRequirement::MustBeInactive, Error);
	if (!Widget)
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return;
	}

	Widget->ActivateWidget();
	UE_LOGF(LogCommonUIToolset, Log, "Activated %ls (%ls)", *Widget->GetName(), *Widget->GetClass()->GetName());
}

void UCommonUIToolset::DeactivateWidget(const FString& WidgetName, int32 LocalPlayerIndex)
{
	FString Error;
	UCommonActivatableWidget* Widget = CommonUIQuery::FindLiveActivatableWidget(
		WidgetName, LocalPlayerIndex, ECommonUIActivationRequirement::MustBeActive, Error);
	if (!Widget)
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return;
	}

	Widget->DeactivateWidget();
	UE_LOGF(LogCommonUIToolset, Log, "Deactivated %ls (%ls)", *Widget->GetName(), *Widget->GetClass()->GetName());
}

void UCommonUIToolset::RefreshActiveRootFocus(int32 LocalPlayerIndex)
{
	FString Error;
	UCommonUIActionRouterBase* Router = CommonUIQuery::FindRouterForPlayer(LocalPlayerIndex, Error);
	if (!Router)
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return;
	}

	Router->RefreshActiveRootFocus();
}

void UCommonUIToolset::SetInputTypeLock(const FString& InputType, const FString& Reason, int32 LocalPlayerIndex)
{
	ECommonInputType ParsedType;
	if (!CommonUIQuery::ParseInputType(InputType, ParsedType))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Unknown InputType '%s'. Valid values: %s."), *InputType, *CommonUIQuery::AllInputTypeNames()));
		return;
	}

	if (Reason.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Reason is empty. The lock is keyed by reason, so RemoveInputTypeLock could not address it."));
		return;
	}

	FString Error;
	UCommonInputSubsystem* InputSubsystem = CommonUIQuery::FindInputSubsystemForPlayer(LocalPlayerIndex, Error);
	if (!InputSubsystem)
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return;
	}

	const FName ReasonName(*Reason);
	InputSubsystem->AddOrRemoveInputTypeLock(ReasonName, ParsedType, /*bAddLock=*/true);

	// AddOrRemoveInputTypeLock drops the lock instead of adding it when the platform does not
	// support the type, so without this check forcing e.g. Touch on desktop would report success
	// and then look like the lock had no effect on focus.
	if (!InputSubsystem->GetCurrentInputLocks().Contains(ReasonName))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("This platform does not support input type '%s', so the lock was rejected."), *CommonUIQuery::InputTypeToString(ParsedType)));
		return;
	}

	UE_LOGF(LogCommonUIToolset, Log, "Locked input type to %ls for player %d (reason '%ls')",
		*CommonUIQuery::InputTypeToString(ParsedType), LocalPlayerIndex, *Reason);
}

void UCommonUIToolset::RemoveInputTypeLock(const FString& Reason, int32 LocalPlayerIndex)
{
	FString Error;
	UCommonInputSubsystem* InputSubsystem = CommonUIQuery::FindInputSubsystemForPlayer(LocalPlayerIndex, Error);
	if (!InputSubsystem)
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return;
	}

	const FName ReasonName(*Reason);
	if (!InputSubsystem->GetCurrentInputLocks().Contains(ReasonName))
	{
		// Silently removing a lock that was never added reads as success and hides a typo'd reason,
		// which then looks like the lock itself had no effect.
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Player %d holds no input type lock with reason '%s'. Call GetInputRoutingState to list the active locks."), LocalPlayerIndex, *Reason));
		return;
	}

	// The input type argument is ignored on removal; the reason is the whole key.
	InputSubsystem->AddOrRemoveInputTypeLock(ReasonName, ECommonInputType::Count, /*bAddLock=*/false);
	UE_LOGF(LogCommonUIToolset, Log, "Removed input type lock '%ls' for player %d", *Reason, LocalPlayerIndex);
}

void UCommonUIToolset::SetTreeVisualization(bool bEnabled, bool bIncludeInactive, bool bShowLabels, bool bLeafmostOnly, bool bShowLegend)
{
	FCommonUITreeVisualizer& Visualizer = FCommonUITreeVisualizer::Get();
	if (!bEnabled)
	{
		Visualizer.Disable();
		return;
	}

	FCommonUIVisualizerConfig Config;
	Config.bIncludeInactive = bIncludeInactive;
	Config.bShowLabels = bShowLabels;
	Config.bLeafmostOnly = bLeafmostOnly;
	Config.bShowLegend = bShowLegend;

	FString Error;
	// No instance of its own to mean, so the whole session: every client window gets an overlay.
	if (!Visualizer.Enable(/*TargetWorld=*/nullptr, Config, Error))
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
	}
}

bool UCommonUIToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}
