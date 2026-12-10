// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	FAmbientLightingVolumeSceneProxy implementation.
=============================================================================*/

#include "AmbientLightingVolumeSceneProxy.h"
#include "Components/AmbientLightingVolumeComponent.h"



FAmbientLightingVolumeSceneProxy::FAmbientLightingVolumeSceneProxy(const UAmbientLightingVolumeComponent* InComponent)
	: VolumeShape(uint8(InComponent->VolumeShape))
	, Tint(InComponent->Tint)
	, SoftTransitionDistance(FMath::Max(0.1f, InComponent->SoftTransitionDistance))
	, VolumeSortPriority(uint8(127 - int8(InComponent->VolumeSortPriority))) // VolumeSortPriority on the component is in [-127,127] and needs to be negated to match expected priority behavior.
{
	Tint = Tint.GetClamped(0.0f, 1.0f);

	UpdateComponentTransform(InComponent->GetComponentTransform());
}

FAmbientLightingVolumeSceneProxy::~FAmbientLightingVolumeSceneProxy()
{
}

void FAmbientLightingVolumeSceneProxy::UpdateComponentTransform(const FTransform& Transform)
{
	VolumeTransform = Transform;
}
