// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TEDS/ChaosVDSelectionInterface.h"

#include "ChaosVDSceneParticle.h"
#include "TEDS/ChaosVDStructTypedElementData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosVDSelectionInterface)

FTedsRowHandle UChaosVDTedsTypedElementBridgeInterface::GetRowHandle(const FTypedElementHandle& InElementHandle) const
{
	const FChaosVDSceneParticle* Particle = Chaos::VD::TypedElementDataUtil::GetStructDataFromTypedElementHandle<FChaosVDSceneParticle>(InElementHandle);
	if (Particle)
	{
		return FTedsRowHandle(Particle->GetTedsRowHandle());
	}
	
	return FTedsRowHandle();
}
