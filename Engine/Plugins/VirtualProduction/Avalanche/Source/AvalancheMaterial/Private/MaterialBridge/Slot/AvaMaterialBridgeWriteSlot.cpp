// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialBridge/Slot/AvaMaterialBridgeWriteSlot.h"

namespace UE::Ava
{

void FMaterialBridgeWriteSlot::SetMaterial(UMaterialInterface* InMaterial)
{
	if (InMaterial != Material)
	{
		SetMaterialInternal(InMaterial);
		OnMaterialChanged();
	}
}

bool FMaterialBridgeWriteSlot::RequestFeature(TConstStructView<FAvaMaterialBridgeFeature> InFeature)
{
	if (InFeature.IsValid())
	{
		return OnFeatureRequest(InFeature);
	}
	return false;
}

void FMaterialBridgeWriteSlot::SetMaterialInternal(UMaterialInterface* InMaterial)
{
	Material = InMaterial;
}

} // UE::Ava
