// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenXRSpatialAnchor.h"
#include "Engine/Engine.h"
#include "IOpenXRSpatialEntitiesModule.h"
#include "IXRTrackingSystem.h"
#include "Logging/LogMacros.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenXRSpatialAnchor, Log, All);

bool UOpenXRSpatialAnchor::IsValidAnchor() const
{
	return EntityHandleAsAtom != 0;
}

FTransform UOpenXRSpatialAnchor::GetCurrentWorldTransform() const
{
	// Without an XRSystem (server, headless cook) tracking-space IS the best
	// available world approximation - mirrors how UMotionControllerComponent degrades.
	if (GEngine == nullptr || !GEngine->XRSystem.IsValid())
	{
		return CurrentTrackingTransform;
	}

	const FTransform TrackingToWorld = GEngine->XRSystem->GetTrackingToWorldTransform();
	return CurrentTrackingTransform * TrackingToWorld;
}

void UOpenXRSpatialAnchor::DestroyAnchor()
{
	// Route through the module so the subsystem's anchor list and the
	// extension plugin's TrackedAnchors stay in sync; fall back to a
	// self-orphan when the plugin is unavailable.
	if (IOpenXRSpatialEntitiesModule::IsAvailable())
	{
		IOpenXRSpatialEntitiesModule::Get().DestroyAnchor(this);
	}
	else
	{
		NativeOrphan();
	}
}

void UOpenXRSpatialAnchor::NativeInitialize(uint64 InEntityHandleAsAtom, uint64 InEntityIdAsAtom)
{
	EntityHandleAsAtom = InEntityHandleAsAtom;
	EntityIdAsAtom = InEntityIdAsAtom;
	CurrentTrackingTransform = FTransform::Identity;
	TrackingState = EOpenXRSpatialAnchorTrackingState::Unknown;
}

void UOpenXRSpatialAnchor::NativeUpdatePose(const FTransform& InTrackingSpaceTransform, EOpenXRSpatialAnchorTrackingState InState)
{
	const EOpenXRSpatialAnchorTrackingState OldState = TrackingState;

	CurrentTrackingTransform = InTrackingSpaceTransform;
	TrackingState = InState;

	if (!bHasLoggedFirstUpdate)
	{
		bHasLoggedFirstUpdate = true;
		const FVector TrackingLoc = InTrackingSpaceTransform.GetLocation();
		UE_LOG(LogOpenXRSpatialAnchor, Log,
			TEXT("NativeUpdatePose (first call) on %s: state=%s trackingLoc=(%.2f, %.2f, %.2f)"),
			*GetName(), *UEnum::GetValueAsString(InState), TrackingLoc.X, TrackingLoc.Y, TrackingLoc.Z);
	}

	// Per-frame heartbeat: fire even when the transform did not change so
	// listeners do not have to poll. World transform is computed once here
	// to keep BP graphs off the GetCurrentWorldTransform call site.
	OnPoseUpdated.Broadcast(GetCurrentWorldTransform(), TrackingState);

	// Edge-triggered, unlike OnPoseUpdated.
	if (OldState != InState)
	{
		OnTrackingStateChanged.Broadcast(OldState, InState);
	}
}

void UOpenXRSpatialAnchor::NativeOrphan()
{
	const EOpenXRSpatialAnchorTrackingState OldState = TrackingState;

	EntityHandleAsAtom = 0;
	EntityIdAsAtom = 0;
	TrackingState = EOpenXRSpatialAnchorTrackingState::Stopped;

	// Surface a Stopped transition for listeners even though no final
	// snapshot frame ever runs.
	if (OldState != EOpenXRSpatialAnchorTrackingState::Stopped)
	{
		OnTrackingStateChanged.Broadcast(OldState, EOpenXRSpatialAnchorTrackingState::Stopped);
	}
}
