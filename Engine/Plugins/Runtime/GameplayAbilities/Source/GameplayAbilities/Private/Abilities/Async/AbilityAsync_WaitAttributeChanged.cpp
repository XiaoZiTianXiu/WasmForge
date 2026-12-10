// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Abilities/Async/AbilityAsync_WaitAttributeChanged.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystemComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AbilityAsync_WaitAttributeChanged)

UAbilityAsync_WaitAttributeChanged* UAbilityAsync_WaitAttributeChanged::WaitForAttributeChanged(AActor* TargetActor, FGameplayAttribute Attribute, bool OnlyTriggerOnce)
{
	UAbilityAsync_WaitAttributeChanged* MyObj = NewObject<UAbilityAsync_WaitAttributeChanged>();
	MyObj->SetAbilityActor(TargetActor);
	MyObj->Attribute = Attribute;
	MyObj->OnlyTriggerOnce = OnlyTriggerOnce;
	return MyObj;
}

void UAbilityAsync_WaitAttributeChanged::Activate()
{
	Super::Activate();

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		MyHandle = ASC->GetGameplayAttributeValueChangeDelegate(Attribute).AddUObject(this, &ThisClass::OnAttributeChanged);
	}
	else
	{
		EndAction();
	}
}

void UAbilityAsync_WaitAttributeChanged::OnAttributeChanged(const FOnAttributeChangeData& ChangeData)
{
	if (ShouldBroadcastDelegates())
	{
		Changed.Broadcast(ChangeData.Attribute, ChangeData.NewValue, ChangeData.OldValue);

		if (OnlyTriggerOnce)
		{
			EndAction();
		}
	}
	else
	{
		EndAction();
	}
}

void UAbilityAsync_WaitAttributeChanged::EndAction()
{
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		ASC->GetGameplayAttributeValueChangeDelegate(Attribute).Remove(MyHandle);
	}
	Super::EndAction();
}

