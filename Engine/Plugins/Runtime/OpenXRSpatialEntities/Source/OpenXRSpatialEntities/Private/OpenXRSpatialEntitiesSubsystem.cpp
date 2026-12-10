// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenXRSpatialEntitiesSubsystem.h"
#include "IOpenXRSpatialEntitiesModule.h"
#include "OpenXRSpatialAnchor.h"
#include "Components/SceneComponent.h"
#include "Engine/HitResult.h"

void UOpenXRSpatialEntitiesSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Lazy load would happen too late to register as an IOpenXRExtensionPlugin.
	IOpenXRSpatialEntitiesModule::Get();
}

void UOpenXRSpatialEntitiesSubsystem::Deinitialize()
{
	if (IOpenXRSpatialEntitiesModule::IsAvailable())
	{
		IOpenXRSpatialEntitiesModule& Module = IOpenXRSpatialEntitiesModule::Get();

		// Iterate a copy because Module.DestroyAnchor mutates Anchors.
		TArray<TObjectPtr<UOpenXRSpatialAnchor>> Pending = MoveTemp(Anchors);
		Anchors.Reset();
		for (const TObjectPtr<UOpenXRSpatialAnchor>& Anchor : Pending)
		{
			Module.DestroyAnchor(Anchor.Get());
		}
	}

	Super::Deinitialize();
}

bool UOpenXRSpatialEntitiesSubsystem::IsSpatialEntitiesSupported() const
{
	if (!IOpenXRSpatialEntitiesModule::IsAvailable())
	{
		return false;
	}
	return IOpenXRSpatialEntitiesModule::Get().IsSpatialEntitiesSupported();
}

bool UOpenXRSpatialEntitiesSubsystem::IsReady() const
{
	if (!IOpenXRSpatialEntitiesModule::IsAvailable())
	{
		return false;
	}
	return IOpenXRSpatialEntitiesModule::Get().IsContextReady();
}

UOpenXRSpatialAnchor* UOpenXRSpatialEntitiesSubsystem::CreateAnchor(UObject* WorldContextObject, const FTransform& InWorldTransform, bool& bOutSuccess)
{
	bOutSuccess = false;

	if (!IOpenXRSpatialEntitiesModule::IsAvailable())
	{
		return nullptr;
	}

	UOpenXRSpatialAnchor* Anchor = IOpenXRSpatialEntitiesModule::Get().CreateAnchor(this, InWorldTransform);
	if (Anchor != nullptr)
	{
		Anchors.Add(Anchor);
		bOutSuccess = true;
	}
	return Anchor;
}

UOpenXRSpatialAnchor* UOpenXRSpatialEntitiesSubsystem::CreateAnchorRelativeTo(UObject* WorldContextObject, USceneComponent* ReferenceComponent, const FTransform& RelativeTransform, bool& bOutSuccess)
{
	bOutSuccess = false;
	if (ReferenceComponent == nullptr)
	{
		return nullptr;
	}
	// Read live so the anchor matches where the component IS this frame.
	const FTransform WorldTransform = RelativeTransform * ReferenceComponent->GetComponentTransform();
	return CreateAnchor(WorldContextObject, WorldTransform, bOutSuccess);
}

UOpenXRSpatialAnchor* UOpenXRSpatialEntitiesSubsystem::CreateAnchorFromHitResult(UObject* WorldContextObject, const FHitResult& Hit, bool& bOutSuccess)
{
	bOutSuccess = false;
	if (!Hit.IsValidBlockingHit())
	{
		return nullptr;
	}
	// +Z faces away from the surface so surface-decal callers get a sane default rotation.
	const FQuat OrientationQuat = FRotationMatrix::MakeFromZ(Hit.ImpactNormal).ToQuat();
	const FTransform WorldTransform(OrientationQuat, Hit.ImpactPoint);
	return CreateAnchor(WorldContextObject, WorldTransform, bOutSuccess);
}

void UOpenXRSpatialEntitiesSubsystem::DestroyAnchor(UOpenXRSpatialAnchor* Anchor)
{
	if (Anchor == nullptr)
	{
		return;
	}

	if (IOpenXRSpatialEntitiesModule::IsAvailable())
	{
		IOpenXRSpatialEntitiesModule::Get().DestroyAnchor(Anchor);
	}

	Anchors.Remove(Anchor);
}

TArray<UOpenXRSpatialAnchor*> UOpenXRSpatialEntitiesSubsystem::GetAnchors() const
{
	TArray<UOpenXRSpatialAnchor*> Result;
	Result.Reserve(Anchors.Num());
	for (const TObjectPtr<UOpenXRSpatialAnchor>& Anchor : Anchors)
	{
		Result.Add(Anchor.Get());
	}
	return Result;
}

UOpenXRSpatialAnchor* UOpenXRSpatialEntitiesSubsystem::GetAnchorByUuid(const FOpenXRSpatialUuid& Uuid) const
{
	if (!Uuid.IsValid())
	{
		return nullptr;
	}
	for (const TObjectPtr<UOpenXRSpatialAnchor>& Anchor : Anchors)
	{
		if (Anchor != nullptr && Anchor->GetPersistedUuid() == Uuid)
		{
			return Anchor.Get();
		}
	}
	return nullptr;
}

void UOpenXRSpatialEntitiesSubsystem::NativeRegisterAnchor(UOpenXRSpatialAnchor* Anchor)
{
	if (Anchor != nullptr && !Anchors.Contains(Anchor))
	{
		Anchors.Add(Anchor);
	}
}

bool UOpenXRSpatialEntitiesSubsystem::IsPersistenceReady() const
{
	if (!IOpenXRSpatialEntitiesModule::IsAvailable())
	{
		return false;
	}
	return IOpenXRSpatialEntitiesModule::Get().IsPersistenceContextReady();
}

void UOpenXRSpatialEntitiesSubsystem::NotifyPermissionsGranted()
{
	if (IOpenXRSpatialEntitiesModule::IsAvailable())
	{
		IOpenXRSpatialEntitiesModule::Get().NotifyPermissionsGranted();
	}
}

bool UOpenXRSpatialEntitiesSubsystem::IsSharingSupported() const
{
	// Reserved for a future XR_*_anchor_sharing binding.
	return false;
}

void UOpenXRSpatialEntitiesSubsystem::PersistAnchor(UOpenXRSpatialAnchor* Anchor, FOpenXRSpatialAnchorPersistedDelegate OnComplete)
{
	// Resolve immediately so the BP graph bound to OnComplete unblocks.
	if (!IOpenXRSpatialEntitiesModule::IsAvailable())
	{
		OnComplete.ExecuteIfBound(EOpenXRSpatialPersistResult::Failed, FOpenXRSpatialUuid{});
		return;
	}

	IOpenXRSpatialEntitiesModule::Get().PersistAnchor(Anchor,
		[OnComplete = MoveTemp(OnComplete)](EOpenXRSpatialPersistResult Result, const FOpenXRSpatialUuid& OutUuid) mutable
		{
			OnComplete.ExecuteIfBound(Result, OutUuid);
		});
}

void UOpenXRSpatialEntitiesSubsystem::UnpersistAnchor(const FOpenXRSpatialUuid& Uuid, FOpenXRSpatialAnchorUnpersistedDelegate OnComplete)
{
	if (!IOpenXRSpatialEntitiesModule::IsAvailable())
	{
		OnComplete.ExecuteIfBound(EOpenXRSpatialPersistResult::Failed);
		return;
	}

	IOpenXRSpatialEntitiesModule::Get().UnpersistAnchor(Uuid,
		[OnComplete = MoveTemp(OnComplete)](EOpenXRSpatialPersistResult Result) mutable
		{
			OnComplete.ExecuteIfBound(Result);
		});
}

void UOpenXRSpatialEntitiesSubsystem::LoadPersistedAnchor(const FOpenXRSpatialUuid& Uuid, FOpenXRSpatialAnchorLoadedDelegate OnComplete)
{
	if (!IOpenXRSpatialEntitiesModule::IsAvailable())
	{
		OnComplete.ExecuteIfBound(EOpenXRSpatialPersistResult::Failed, nullptr);
		return;
	}

	// `this` captured weakly: subsystem may be Deinitialize'd before the
	// future completes. NativeRegisterAnchor is skipped in that case.
	TWeakObjectPtr<UOpenXRSpatialEntitiesSubsystem> WeakThis = this;

	IOpenXRSpatialEntitiesModule::Get().LoadPersistedAnchor(this, Uuid,
		[WeakThis, OnComplete = MoveTemp(OnComplete)](EOpenXRSpatialPersistResult Result, UOpenXRSpatialAnchor* OutAnchor) mutable
		{
			if (Result == EOpenXRSpatialPersistResult::Success && OutAnchor != nullptr)
			{
				if (UOpenXRSpatialEntitiesSubsystem* Pinned = WeakThis.Get())
				{
					Pinned->NativeRegisterAnchor(OutAnchor);
				}
			}
			OnComplete.ExecuteIfBound(Result, OutAnchor);
		});
}

void UOpenXRSpatialEntitiesSubsystem::EnumeratePersistedAnchors(FOpenXRSpatialAnchorsEnumeratedDelegate OnComplete)
{
	if (!IOpenXRSpatialEntitiesModule::IsAvailable())
	{
		OnComplete.ExecuteIfBound(EOpenXRSpatialPersistResult::Failed, TArray<FOpenXRSpatialUuid>{});
		return;
	}

	IOpenXRSpatialEntitiesModule::Get().EnumeratePersistedAnchors(
		[OnComplete = MoveTemp(OnComplete)](EOpenXRSpatialPersistResult Result, const TArray<FOpenXRSpatialUuid>& OutUuids) mutable
		{
			OnComplete.ExecuteIfBound(Result, OutUuids);
		});
}
