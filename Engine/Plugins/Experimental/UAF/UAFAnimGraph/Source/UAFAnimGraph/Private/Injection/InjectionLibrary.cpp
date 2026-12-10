// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Injection/InjectionLibrary.h"

#include "Animation/AnimMontage.h"
#include "Component/AnimNextComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InjectionLibrary)

bool UUAFInjectionLibrary::IsSlotActive(const UUAFComponent* UAFComponent, FName SlotNodeName)
{
	if (UAFComponent && SlotNodeName != NAME_None)
	{
		if (const AActor* UAFActor = UAFComponent->GetOwner())
		{
			if (const USkeletalMeshComponent* SkeletalMeshComponent = UAFActor->FindComponentByClass<USkeletalMeshComponent>())
			{
				if (SkeletalMeshComponent->bEnableAnimation)
				{
					return false;
				}
				
				if (const UAnimInstance* UsedAnimInstance = SkeletalMeshComponent->GetAnimInstance())
				{
					for (const FAnimMontageInstance* MontageInstance : UsedAnimInstance->MontageInstances)
					{
						if (MontageInstance->IsActive()
							&& MontageInstance->Montage->IsValidSlot(SlotNodeName))
						{
							return true;
						}
					}
				}
			}
		}
	}
	
	return false;
}