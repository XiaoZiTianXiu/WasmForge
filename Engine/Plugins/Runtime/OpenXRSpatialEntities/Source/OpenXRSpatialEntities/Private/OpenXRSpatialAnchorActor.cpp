// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenXRSpatialAnchorActor.h"
#include "OpenXRSpatialAnchorComponent.h"
#include "Logging/LogMacros.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenXRSpatialAnchorActor, Log, All);

AOpenXRSpatialAnchorActor::AOpenXRSpatialAnchorActor()
{
	// Pose updates flow through the component's OnPoseUpdated handler, not actor tick.
	PrimaryActorTick.bCanEverTick = false;

	AnchorComponent = CreateDefaultSubobject<UOpenXRSpatialAnchorComponent>(TEXT("AnchorComponent"));
	RootComponent = AnchorComponent;
}

void AOpenXRSpatialAnchorActor::BeginPlay()
{
	Super::BeginPlay();
	UE_LOG(LogOpenXRSpatialAnchorActor, Log,
		TEXT("BeginPlay: %s autoInit=%s initialUuid=%s"),
		*GetName(),
		bAutoInitializeAnchor ? TEXT("yes") : TEXT("no"),
		*InitialUuid.Guid.ToString(EGuidFormats::DigitsWithHyphens));
	if (bAutoInitializeAnchor)
	{
		Initialize();
	}
}

void AOpenXRSpatialAnchorActor::Initialize()
{
	if (AnchorComponent == nullptr)
	{
		UE_LOG(LogOpenXRSpatialAnchorActor, Warning,
			TEXT("Initialize: %s has no AnchorComponent; aborting."), *GetName());
		return;
	}

	if (InitialUuid.IsValid())
	{
		// Anchor is already persisted (that's the source of the UUID), so the
		// create-only bAutoPersistAfterCreate flag is intentionally ignored here.
		UE_LOG(LogOpenXRSpatialAnchorActor, Log,
			TEXT("Initialize: %s taking LOAD path with uuid=%s"),
			*GetName(), *InitialUuid.Guid.ToString(EGuidFormats::DigitsWithHyphens));
		AnchorComponent->LoadAnchor(InitialUuid);
	}
	else
	{
		// CreateAnchor is synchronous; Persist is async and surfaces through
		// AnchorComponent->OnAnchorPersisted - bind that to capture the UUID.
		UE_LOG(LogOpenXRSpatialAnchorActor, Log,
			TEXT("Initialize: %s taking CREATE path (InitialUuid is invalid)."), *GetName());
		const bool bCreated = AnchorComponent->CreateAnchor();
		if (bCreated && bAutoPersistAfterCreate)
		{
			AnchorComponent->Persist();
		}
	}
}
