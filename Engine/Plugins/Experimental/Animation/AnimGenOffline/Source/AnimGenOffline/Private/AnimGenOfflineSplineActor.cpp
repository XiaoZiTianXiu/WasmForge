// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineSplineActor.h"

#include "Components/SceneComponent.h"

AAnimGenOfflineSplineActor::AAnimGenOfflineSplineActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
#if WITH_EDITORONLY_DATA
	// Override the parent rail's default. bShowRailVisualization is Transient so it is never saved.
	// Without this the rail-preview meshes reappear each time the spawnable is re-spawned.
	bShowRailVisualization = false;
#endif
}

UCineSplineComponent* AAnimGenOfflineSplineActor::GetSplineComponent() const
{
	return GetCineSplineComponent();
}

void AAnimGenOfflineSplineActor::ApplyRailPosition()
{
	UpdateRailComponents();
}

void AAnimGenOfflineSplineActor::UpdateRailComponents()
{
	Super::UpdateRailComponents();

	// The engine rail places its mount only with a world and a spline. The offset turns the mount about the up axis from there.
	USceneComponent* Mount = GetDefaultAttachComponent();
	if (!Mount || FacingYawOffset == 0.0f || !GetWorld() || !GetCineSplineComponent())
	{
		return;
	}
	FRotator MountRotation = Mount->GetComponentRotation();
	MountRotation.Yaw += static_cast<double>(FacingYawOffset);
	Mount->SetWorldRotation(MountRotation);
}
