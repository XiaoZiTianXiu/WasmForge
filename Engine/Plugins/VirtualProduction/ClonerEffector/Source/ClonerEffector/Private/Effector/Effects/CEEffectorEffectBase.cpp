// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Effector/Effects/CEEffectorEffectBase.h"

#include "Effector/CEEffectorComponent.h"

void UCEEffectorEffectBase::OnExtensionParametersChanged(UCEEffectorComponent* InComponent)
{
	Super::OnExtensionParametersChanged(InComponent);
	
	UpdateEffectChannelData(InComponent->GetChannelData(), /** Enabled */true);
}

void UCEEffectorEffectBase::OnExtensionDeactivated()
{
	Super::OnExtensionDeactivated();

	if (UCEEffectorComponent* EffectorComponent = GetEffectorComponent())
	{
		UpdateEffectChannelData(EffectorComponent->GetChannelData(), /** Enabled */false);
	}
}
