// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/OpenXRSpatialEntitiesAsyncActions.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "OpenXRSpatialAnchor.h"
#include "OpenXRSpatialEntitiesSubsystem.h"

namespace
{
	UOpenXRSpatialEntitiesSubsystem* GetSubsystem()
	{
		return GEngine != nullptr ? GEngine->GetEngineSubsystem<UOpenXRSpatialEntitiesSubsystem>() : nullptr;
	}
}

// --- Persist ---

UOpenXRPersistAnchorAsyncAction* UOpenXRPersistAnchorAsyncAction::PersistSpatialAnchor(
	UObject* WorldContextObject, UOpenXRSpatialAnchor* Anchor)
{
	UOpenXRPersistAnchorAsyncAction* Action = NewObject<UOpenXRPersistAnchorAsyncAction>();
	Action->InputAnchor = Anchor;
	Action->RegisterWithGameInstance(WorldContextObject);
	return Action;
}

void UOpenXRPersistAnchorAsyncAction::Activate()
{
	UOpenXRSpatialEntitiesSubsystem* Subsystem = GetSubsystem();
	if (Subsystem == nullptr || InputAnchor == nullptr)
	{
		HandleCompleted(EOpenXRSpatialPersistResult::Failed, FOpenXRSpatialUuid{});
		return;
	}

	FOpenXRSpatialAnchorPersistedDelegate Delegate;
	Delegate.BindDynamic(this, &UOpenXRPersistAnchorAsyncAction::HandleCompleted);
	Subsystem->PersistAnchor(InputAnchor, Delegate);
}

void UOpenXRPersistAnchorAsyncAction::HandleCompleted(EOpenXRSpatialPersistResult Result, FOpenXRSpatialUuid Uuid)
{
	if (Result == EOpenXRSpatialPersistResult::Success)
	{
		OnSuccess.Broadcast(Result, Uuid);
	}
	else
	{
		OnFailed.Broadcast(Result, Uuid);
	}
	SetReadyToDestroy();
}

// --- Unpersist ---

UOpenXRUnpersistAnchorAsyncAction* UOpenXRUnpersistAnchorAsyncAction::UnpersistSpatialAnchor(
	UObject* WorldContextObject, FOpenXRSpatialUuid Uuid)
{
	UOpenXRUnpersistAnchorAsyncAction* Action = NewObject<UOpenXRUnpersistAnchorAsyncAction>();
	Action->InputUuid = Uuid;
	Action->RegisterWithGameInstance(WorldContextObject);
	return Action;
}

void UOpenXRUnpersistAnchorAsyncAction::Activate()
{
	UOpenXRSpatialEntitiesSubsystem* Subsystem = GetSubsystem();
	if (Subsystem == nullptr)
	{
		HandleCompleted(EOpenXRSpatialPersistResult::Failed);
		return;
	}

	FOpenXRSpatialAnchorUnpersistedDelegate Delegate;
	Delegate.BindDynamic(this, &UOpenXRUnpersistAnchorAsyncAction::HandleCompleted);
	Subsystem->UnpersistAnchor(InputUuid, Delegate);
}

void UOpenXRUnpersistAnchorAsyncAction::HandleCompleted(EOpenXRSpatialPersistResult Result)
{
	if (Result == EOpenXRSpatialPersistResult::Success)
	{
		OnSuccess.Broadcast(Result);
	}
	else
	{
		OnFailed.Broadcast(Result);
	}
	SetReadyToDestroy();
}

// --- Load ---

UOpenXRLoadPersistedAnchorAsyncAction* UOpenXRLoadPersistedAnchorAsyncAction::LoadPersistedSpatialAnchor(
	UObject* WorldContextObject, FOpenXRSpatialUuid Uuid)
{
	UOpenXRLoadPersistedAnchorAsyncAction* Action = NewObject<UOpenXRLoadPersistedAnchorAsyncAction>();
	Action->InputUuid = Uuid;
	Action->RegisterWithGameInstance(WorldContextObject);
	return Action;
}

void UOpenXRLoadPersistedAnchorAsyncAction::Activate()
{
	UOpenXRSpatialEntitiesSubsystem* Subsystem = GetSubsystem();
	if (Subsystem == nullptr)
	{
		HandleCompleted(EOpenXRSpatialPersistResult::Failed, nullptr);
		return;
	}

	FOpenXRSpatialAnchorLoadedDelegate Delegate;
	Delegate.BindDynamic(this, &UOpenXRLoadPersistedAnchorAsyncAction::HandleCompleted);
	Subsystem->LoadPersistedAnchor(InputUuid, Delegate);
}

void UOpenXRLoadPersistedAnchorAsyncAction::HandleCompleted(EOpenXRSpatialPersistResult Result, UOpenXRSpatialAnchor* Anchor)
{
	if (Result == EOpenXRSpatialPersistResult::Success)
	{
		OnSuccess.Broadcast(Result, Anchor);
	}
	else
	{
		OnFailed.Broadcast(Result, Anchor);
	}
	SetReadyToDestroy();
}

// --- Enumerate ---

UOpenXREnumeratePersistedAnchorsAsyncAction* UOpenXREnumeratePersistedAnchorsAsyncAction::EnumeratePersistedSpatialAnchors(
	UObject* WorldContextObject)
{
	UOpenXREnumeratePersistedAnchorsAsyncAction* Action = NewObject<UOpenXREnumeratePersistedAnchorsAsyncAction>();
	Action->RegisterWithGameInstance(WorldContextObject);
	return Action;
}

void UOpenXREnumeratePersistedAnchorsAsyncAction::Activate()
{
	UOpenXRSpatialEntitiesSubsystem* Subsystem = GetSubsystem();
	if (Subsystem == nullptr)
	{
		HandleCompleted(EOpenXRSpatialPersistResult::Failed, TArray<FOpenXRSpatialUuid>{});
		return;
	}

	FOpenXRSpatialAnchorsEnumeratedDelegate Delegate;
	Delegate.BindDynamic(this, &UOpenXREnumeratePersistedAnchorsAsyncAction::HandleCompleted);
	Subsystem->EnumeratePersistedAnchors(Delegate);
}

void UOpenXREnumeratePersistedAnchorsAsyncAction::HandleCompleted(EOpenXRSpatialPersistResult Result, const TArray<FOpenXRSpatialUuid>& Uuids)
{
	if (Result == EOpenXRSpatialPersistResult::Success)
	{
		OnSuccess.Broadcast(Result, Uuids);
	}
	else
	{
		OnFailed.Broadcast(Result, Uuids);
	}
	SetReadyToDestroy();
}

// --- Wait for ready ---

UOpenXRWaitForSpatialEntitiesReadyAsyncAction* UOpenXRWaitForSpatialEntitiesReadyAsyncAction::WaitForSpatialEntitiesReady(
	UObject* WorldContextObject)
{
	UOpenXRWaitForSpatialEntitiesReadyAsyncAction* Action = NewObject<UOpenXRWaitForSpatialEntitiesReadyAsyncAction>();
	Action->RegisterWithGameInstance(WorldContextObject);
	return Action;
}

void UOpenXRWaitForSpatialEntitiesReadyAsyncAction::Activate()
{
	UOpenXRSpatialEntitiesSubsystem* Subsystem = GetSubsystem();
	if (Subsystem == nullptr || !Subsystem->IsSpatialEntitiesSupported())
	{
		OnFailed.Broadcast();
		SetReadyToDestroy();
		return;
	}

	// Same-frame resolution so simple init graphs don't pay a frame of latency.
	if (Subsystem->IsReady() && Subsystem->IsPersistenceReady())
	{
		OnReady.Broadcast();
		SetReadyToDestroy();
		return;
	}

	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(
		this, &UOpenXRWaitForSpatialEntitiesReadyAsyncAction::Tick));
}

bool UOpenXRWaitForSpatialEntitiesReadyAsyncAction::Tick(float /*DeltaTime*/)
{
	UOpenXRSpatialEntitiesSubsystem* Subsystem = GetSubsystem();
	if (Subsystem == nullptr || !Subsystem->IsSpatialEntitiesSupported())
	{
		OnFailed.Broadcast();
		SetReadyToDestroy();
		return false;
	}
	if (Subsystem->IsReady() && Subsystem->IsPersistenceReady())
	{
		OnReady.Broadcast();
		SetReadyToDestroy();
		return false;
	}
	return true;
}

void UOpenXRWaitForSpatialEntitiesReadyAsyncAction::SetReadyToDestroy()
{
	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}
	Super::SetReadyToDestroy();
}

// --- Create + wait for tracking ---

UOpenXRCreateAnchorAsyncAction* UOpenXRCreateAnchorAsyncAction::CreateSpatialAnchorAndWaitForTracking(
	UObject* WorldContextObject, const FTransform& WorldTransform)
{
	UOpenXRCreateAnchorAsyncAction* Action = NewObject<UOpenXRCreateAnchorAsyncAction>();
	Action->InputTransform = WorldTransform;
	Action->WorldContext = WorldContextObject;
	Action->RegisterWithGameInstance(WorldContextObject);
	return Action;
}

void UOpenXRCreateAnchorAsyncAction::Activate()
{
	UOpenXRSpatialEntitiesSubsystem* Subsystem = GetSubsystem();
	if (Subsystem == nullptr)
	{
		OnFailed.Broadcast(nullptr);
		SetReadyToDestroy();
		return;
	}

	bool bCreated = false;
	CreatedAnchor = Subsystem->CreateAnchor(WorldContext.Get(), InputTransform, bCreated);
	if (!bCreated || CreatedAnchor == nullptr)
	{
		OnFailed.Broadcast(nullptr);
		SetReadyToDestroy();
		return;
	}

	// CreateAnchor seeds TrackingState=Tracking on the happy path; same-frame resolve.
	if (CreatedAnchor->GetTrackingState() == EOpenXRSpatialAnchorTrackingState::Tracking)
	{
		OnReady.Broadcast(CreatedAnchor);
		SetReadyToDestroy();
		return;
	}

	CreatedAnchor->OnPoseUpdated.AddDynamic(this, &UOpenXRCreateAnchorAsyncAction::HandlePoseUpdated);

	// Watchdog so a runtime that parks the anchor in Unknown/Paused
	// indefinitely (or stops broadcasting) cannot hang the BP graph.
	WatchdogHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UOpenXRCreateAnchorAsyncAction::HandleTimeout),
		TrackingPromotionTimeoutSeconds);
}

void UOpenXRCreateAnchorAsyncAction::HandlePoseUpdated(FTransform WorldTransform, EOpenXRSpatialAnchorTrackingState NewState)
{
	if (NewState == EOpenXRSpatialAnchorTrackingState::Tracking)
	{
		StopWatching();
		OnReady.Broadcast(CreatedAnchor);
		SetReadyToDestroy();
	}
	else if (NewState == EOpenXRSpatialAnchorTrackingState::Stopped)
	{
		// Stopped without ever reaching Tracking: fail rather than hang.
		StopWatching();
		OnFailed.Broadcast(CreatedAnchor);
		SetReadyToDestroy();
	}
	// Unknown / Paused: keep waiting; the watchdog will resolve if no progress.
}

bool UOpenXRCreateAnchorAsyncAction::HandleTimeout(float DeltaTime)
{
	StopWatching();
	OnFailed.Broadcast(CreatedAnchor);
	SetReadyToDestroy();
	return false;
}

void UOpenXRCreateAnchorAsyncAction::StopWatching()
{
	if (CreatedAnchor != nullptr)
	{
		CreatedAnchor->OnPoseUpdated.RemoveDynamic(this, &UOpenXRCreateAnchorAsyncAction::HandlePoseUpdated);
	}
	if (WatchdogHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(WatchdogHandle);
		WatchdogHandle.Reset();
	}
}

void UOpenXRCreateAnchorAsyncAction::SetReadyToDestroy()
{
	// Defensive: ensures the ticker and OnPoseUpdated binding don't outlive
	// this action when destruction comes from a non-completion path (game
	// instance teardown, world unload). Mirrors the pattern used by
	// UOpenXRWaitForSpatialEntitiesReadyAsyncAction.
	StopWatching();
	Super::SetReadyToDestroy();
}
