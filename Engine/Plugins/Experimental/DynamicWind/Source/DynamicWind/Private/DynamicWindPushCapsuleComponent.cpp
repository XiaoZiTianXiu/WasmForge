// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindPushCapsuleComponent.h"

#include "DynamicWindSubsystem.h"
#include "Engine/World.h"

UDynamicWindPushCapsuleComponent::UDynamicWindPushCapsuleComponent()
{
	PrimaryComponentTick.bCanEverTick          = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	bWantsOnUpdateTransform = true;

	// Push capsules don't participate in collision; they're a spatial query primitive only.
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCollisionResponseToAllChannels(ECR_Ignore);

	// Default visualization color so the wireframe capsule reads as "wind push" in the editor.
	ShapeColor = FColor(230, 160, 80);
	CapsuleRadius     = 50.0f;
	CapsuleHalfHeight = 90.0f;
}

void UDynamicWindPushCapsuleComponent::SetStrength(float InStrength)
{
	const float Clamped = FMath::Max(InStrength, 0.0f);
	if (FMath::IsNearlyEqual(Strength, Clamped))
	{
		return;
	}
	Strength = Clamped;
	PushUpdate();
}

void UDynamicWindPushCapsuleComponent::SetPenetrationFalloff(float InPenetrationFalloff)
{
	const float Clamped = FMath::Max(InPenetrationFalloff, 0.0f);
	if (FMath::IsNearlyEqual(PenetrationFalloff, Clamped))
	{
		return;
	}
	PenetrationFalloff = Clamped;
	PushUpdate();
}

void UDynamicWindPushCapsuleComponent::OnRegister()
{
	Super::OnRegister();

	if (HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
	{
		return;
	}

	RegisterWithSubsystem();
}

void UDynamicWindPushCapsuleComponent::OnUnregister()
{
	UnregisterFromSubsystem();
	Super::OnUnregister();
}

void UDynamicWindPushCapsuleComponent::OnUpdateTransform(EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport)
{
	Super::OnUpdateTransform(UpdateTransformFlags, Teleport);
	PushUpdate();
}

#if WITH_EDITOR
void UDynamicWindPushCapsuleComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	PushUpdate();
}
#endif

FDynamicWindPushCapsuleParameters UDynamicWindPushCapsuleComponent::BuildParameters() const
{
	// UCapsuleComponent's local +Z is the capsule axis. A/B are the spine endpoints (the
	// centers of the two hemisphere caps), which sit (HalfHeight - Radius) from the origin
	// along the local +Z. The cap surfaces extend an additional Radius beyond them.
	//
	// Use the UNSCALED local spine half-length here. WorldXfm.TransformPosition applies the
	// component's scale during the world transform, so passing in pre-scaled values would
	// apply scale twice. Radius is a scalar so we use the scaled value directly.
	const FTransform& WorldXfm = GetComponentTransform();
	const float UnscaledSpineHalfLength = CapsuleHalfHeight - CapsuleRadius;

	FDynamicWindPushCapsuleParameters Params;
	Params.A = WorldXfm.TransformPosition(FVector(0.0, 0.0, -UnscaledSpineHalfLength));
	Params.B = WorldXfm.TransformPosition(FVector(0.0, 0.0,  UnscaledSpineHalfLength));
	Params.Radius             = GetScaledCapsuleRadius();
	Params.Strength           = Strength;
	Params.PenetrationFalloff = PenetrationFalloff;
	return Params;
}

void UDynamicWindPushCapsuleComponent::RegisterWithSubsystem()
{
	if (Handle.IsValid())
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	UDynamicWindSubsystem* Subsystem = World->GetSubsystem<UDynamicWindSubsystem>();
	if (!Subsystem)
	{
		return;
	}
	Handle = Subsystem->RegisterPushCapsule(BuildParameters());
}

void UDynamicWindPushCapsuleComponent::UnregisterFromSubsystem()
{
	if (!Handle.IsValid())
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		if (UDynamicWindSubsystem* Subsystem = World->GetSubsystem<UDynamicWindSubsystem>())
		{
			Subsystem->ReleasePushCapsule(Handle);
		}
	}
	Handle = {};
}

void UDynamicWindPushCapsuleComponent::PushUpdate()
{
	if (!Handle.IsValid())
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	UDynamicWindSubsystem* Subsystem = World->GetSubsystem<UDynamicWindSubsystem>();
	if (!Subsystem)
	{
		return;
	}
	Subsystem->UpdatePushCapsule(Handle, BuildParameters());
}
