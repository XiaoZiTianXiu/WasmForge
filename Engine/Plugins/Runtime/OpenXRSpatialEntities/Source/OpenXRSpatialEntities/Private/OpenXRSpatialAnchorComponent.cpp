// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenXRSpatialAnchorComponent.h"
#include "OpenXRSpatialAnchor.h"
#include "OpenXRSpatialEntitiesSubsystem.h"
#include "Engine/Engine.h"
#include "GameFramework/Actor.h"
#include "Logging/LogMacros.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenXRSpatialAnchorComponent, Log, All);

namespace
{
	UOpenXRSpatialEntitiesSubsystem* GetSpatialSubsystem()
	{
		// GEngine can be null very early in module load - caller tolerates null.
		return GEngine != nullptr
			? GEngine->GetEngineSubsystem<UOpenXRSpatialEntitiesSubsystem>()
			: nullptr;
	}
}

UOpenXRSpatialAnchorComponent::UOpenXRSpatialAnchorComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UOpenXRSpatialAnchorComponent::BeginPlay()
{
	Super::BeginPlay();

	// Re-subscribe if the component was bound in the editor before play.
	if (BoundAnchor != nullptr)
	{
		BoundAnchor->OnPoseUpdated.AddUniqueDynamic(this, &UOpenXRSpatialAnchorComponent::HandleAnchorPoseUpdated);
		ApplyAnchorTransform();
	}
}

void UOpenXRSpatialAnchorComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (BoundAnchor != nullptr)
	{
		BoundAnchor->OnPoseUpdated.RemoveDynamic(this, &UOpenXRSpatialAnchorComponent::HandleAnchorPoseUpdated);
	}
	Super::EndPlay(EndPlayReason);
}

void UOpenXRSpatialAnchorComponent::SetBoundAnchor(UOpenXRSpatialAnchor* InAnchor)
{
	if (BoundAnchor == InAnchor)
	{
		return;
	}

	if (BoundAnchor != nullptr)
	{
		BoundAnchor->OnPoseUpdated.RemoveDynamic(this, &UOpenXRSpatialAnchorComponent::HandleAnchorPoseUpdated);
	}

	BoundAnchor = InAnchor;
	bHasLoggedFirstPose = false;
	UE_LOG(LogOpenXRSpatialAnchorComponent, Log,
		TEXT("SetBoundAnchor: bound=%s"),
		BoundAnchor != nullptr ? *BoundAnchor->GetName() : TEXT("null"));

	if (BoundAnchor != nullptr)
	{
		BoundAnchor->OnPoseUpdated.AddUniqueDynamic(this, &UOpenXRSpatialAnchorComponent::HandleAnchorPoseUpdated);
		// Snap so the owner does not visibly lag a frame on first bind.
		ApplyAnchorTransform();
	}
}

void UOpenXRSpatialAnchorComponent::HandleAnchorPoseUpdated(FTransform WorldTransform, EOpenXRSpatialAnchorTrackingState NewState)
{
	if (!bHasLoggedFirstPose)
	{
		bHasLoggedFirstPose = true;
		const FVector Loc = WorldTransform.GetLocation();
		UE_LOG(LogOpenXRSpatialAnchorComponent, Log,
			TEXT("First pose update: state=%s loc=(%.2f, %.2f, %.2f)"),
			*UEnum::GetValueAsString(NewState), Loc.X, Loc.Y, Loc.Z);
	}

	if (bHideOwnerWhenAnchorOrphaned)
	{
		if (AActor* Owner = GetOwner())
		{
			Owner->SetActorHiddenInGame(NewState == EOpenXRSpatialAnchorTrackingState::Stopped);
		}
	}

	if (NewState != EOpenXRSpatialAnchorTrackingState::Stopped)
	{
		SetWorldTransform(WorldTransform);
	}
}

void UOpenXRSpatialAnchorComponent::ApplyAnchorTransform()
{
	if (BoundAnchor == nullptr)
	{
		return;
	}

	const bool bAnchorValid = BoundAnchor->IsValidAnchor();
	if (bHideOwnerWhenAnchorOrphaned)
	{
		if (AActor* Owner = GetOwner())
		{
			Owner->SetActorHiddenInGame(!bAnchorValid);
		}
	}

	if (bAnchorValid)
	{
		// GetCurrentWorldTransform re-composes against the live
		// TrackingToWorld each call so recenters / teleports stay correct.
		SetWorldTransform(BoundAnchor->GetCurrentWorldTransform());
	}
}

bool UOpenXRSpatialAnchorComponent::CreateAnchor()
{
	// Refuse rather than leak the bound runtime entity by overwriting.
	if (BoundAnchor != nullptr)
	{
		OnAnchorCreated.Broadcast(this, false);
		return false;
	}

	UOpenXRSpatialEntitiesSubsystem* Subsystem = GetSpatialSubsystem();
	if (Subsystem == nullptr)
	{
		OnAnchorCreated.Broadcast(this, false);
		return false;
	}

	bool bSubsystemSuccess = false;
	UOpenXRSpatialAnchor* NewAnchor = Subsystem->CreateAnchor(this, GetComponentTransform(), bSubsystemSuccess);
	if (NewAnchor == nullptr || !bSubsystemSuccess)
	{
		OnAnchorCreated.Broadcast(this, false);
		return false;
	}

	SetBoundAnchor(NewAnchor);
	OnAnchorCreated.Broadcast(this, true);
	return true;
}

void UOpenXRSpatialAnchorComponent::LoadAnchor(const FOpenXRSpatialUuid& Uuid)
{
	UE_LOG(LogOpenXRSpatialAnchorComponent, Log,
		TEXT("LoadAnchor entered: uuid=%s alreadyBound=%s"),
		*Uuid.Guid.ToString(EGuidFormats::DigitsWithHyphens),
		BoundAnchor != nullptr ? TEXT("yes") : TEXT("no"));

	// Refuse rather than race two concurrent loads onto the same component.
	if (BoundAnchor != nullptr)
	{
		UE_LOG(LogOpenXRSpatialAnchorComponent, Warning,
			TEXT("LoadAnchor refused: an anchor is already bound to this component."));
		OnAnchorLoaded.Broadcast(this, false);
		return;
	}

	UOpenXRSpatialEntitiesSubsystem* Subsystem = GetSpatialSubsystem();
	if (Subsystem == nullptr || !Uuid.IsValid())
	{
		UE_LOG(LogOpenXRSpatialAnchorComponent, Warning,
			TEXT("LoadAnchor refused: subsystem=%s uuidValid=%s"),
			Subsystem != nullptr ? TEXT("ok") : TEXT("null"),
			Uuid.IsValid() ? TEXT("yes") : TEXT("no"));
		OnAnchorLoaded.Broadcast(this, false);
		return;
	}

	FOpenXRSpatialAnchorLoadedDelegate Delegate;
	Delegate.BindUFunction(this, FName("HandleLoadComplete"));
	Subsystem->LoadPersistedAnchor(Uuid, Delegate);
}

void UOpenXRSpatialAnchorComponent::DestroyAnchor()
{
	if (BoundAnchor == nullptr)
	{
		return;
	}

	UOpenXRSpatialAnchor* Anchor = BoundAnchor;
	SetBoundAnchor(nullptr);

	if (UOpenXRSpatialEntitiesSubsystem* Subsystem = GetSpatialSubsystem())
	{
		Subsystem->DestroyAnchor(Anchor);
	}
}

void UOpenXRSpatialAnchorComponent::Persist()
{
	UOpenXRSpatialEntitiesSubsystem* Subsystem = GetSpatialSubsystem();
	if (Subsystem == nullptr || BoundAnchor == nullptr)
	{
		OnAnchorPersisted.Broadcast(this, FOpenXRSpatialUuid{}, false);
		return;
	}

	FOpenXRSpatialAnchorPersistedDelegate Delegate;
	Delegate.BindUFunction(this, FName("HandlePersistComplete"));
	Subsystem->PersistAnchor(BoundAnchor, Delegate);
}

void UOpenXRSpatialAnchorComponent::Unpersist()
{
	UOpenXRSpatialEntitiesSubsystem* Subsystem = GetSpatialSubsystem();
	const FOpenXRSpatialUuid Uuid = GetPersistedUuid();
	if (Subsystem == nullptr || !Uuid.IsValid())
	{
		OnAnchorUnpersisted.Broadcast(this, false);
		return;
	}

	FOpenXRSpatialAnchorUnpersistedDelegate Delegate;
	Delegate.BindUFunction(this, FName("HandleUnpersistComplete"));
	Subsystem->UnpersistAnchor(Uuid, Delegate);
}

bool UOpenXRSpatialAnchorComponent::IsAnchorBound() const
{
	return BoundAnchor != nullptr && BoundAnchor->IsValidAnchor();
}

FOpenXRSpatialUuid UOpenXRSpatialAnchorComponent::GetPersistedUuid() const
{
	return BoundAnchor != nullptr ? BoundAnchor->GetPersistedUuid() : FOpenXRSpatialUuid{};
}

void UOpenXRSpatialAnchorComponent::HandleLoadComplete(EOpenXRSpatialPersistResult Result, UOpenXRSpatialAnchor* OutAnchor)
{
	const bool bSuccess = (Result == EOpenXRSpatialPersistResult::Success) && OutAnchor != nullptr;
	UE_LOG(LogOpenXRSpatialAnchorComponent, Log,
		TEXT("HandleLoadComplete: result=%s anchor=%s -> bSuccess=%s"),
		*UEnum::GetValueAsString(Result),
		OutAnchor != nullptr ? *OutAnchor->GetName() : TEXT("null"),
		bSuccess ? TEXT("yes") : TEXT("no"));
	if (bSuccess)
	{
		SetBoundAnchor(OutAnchor);
	}
	OnAnchorLoaded.Broadcast(this, bSuccess);
}

void UOpenXRSpatialAnchorComponent::HandlePersistComplete(EOpenXRSpatialPersistResult Result, FOpenXRSpatialUuid OutUuid)
{
	const bool bSuccess = (Result == EOpenXRSpatialPersistResult::Success);
	OnAnchorPersisted.Broadcast(this, OutUuid, bSuccess);
}

void UOpenXRSpatialAnchorComponent::HandleUnpersistComplete(EOpenXRSpatialPersistResult Result)
{
	const bool bSuccess = (Result == EOpenXRSpatialPersistResult::Success);
	OnAnchorUnpersisted.Broadcast(this, bSuccess);
}
