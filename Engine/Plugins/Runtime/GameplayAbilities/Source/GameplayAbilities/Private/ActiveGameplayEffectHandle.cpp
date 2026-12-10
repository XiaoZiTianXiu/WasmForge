// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActiveGameplayEffectHandle.h"
#include "AbilitySystemComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ActiveGameplayEffectHandle)

FActiveGameplayEffectHandle FActiveGameplayEffectHandle::GetInstantExecutedHandle()
{
	FActiveGameplayEffectHandle InstantGEHandle;
	InstantGEHandle.bPassedFiltersAndWasExecuted = true;

	return InstantGEHandle;
}

FActiveGameplayEffectHandle FActiveGameplayEffectHandle::GenerateNewHandle(UAbilitySystemComponent* OwningComponent)
{
	ensureMsgf(OwningComponent, TEXT("%hs called with null OwningComponent"), __FUNCTION__);

	FActiveGameplayEffectHandle Out;
	Out.Init(OwningComponent, &UAbilitySystemComponent::NextActiveGameplayEffectHandleCounter);
	Out.bPassedFiltersAndWasExecuted = true;
	return Out;
}

UAbilitySystemComponent* FActiveGameplayEffectHandle::GetOwningAbilitySystemComponent() const
{
	if (UAbilitySystemComponent* OwningASC = GetOwner())
	{
		// Check if this ActiveGE is still valid.  Note: This will fail if PendingRemove is true
		if (const FActiveGameplayEffect* ActiveGE = OwningASC->GetActiveGameplayEffect(*this))
		{
			return OwningASC;
		}
	}

	return nullptr;
}
