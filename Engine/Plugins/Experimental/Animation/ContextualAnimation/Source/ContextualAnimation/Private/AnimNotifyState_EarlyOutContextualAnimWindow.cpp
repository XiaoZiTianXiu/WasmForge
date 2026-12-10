// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNotifyState_EarlyOutContextualAnimWindow.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ContextualAnimSceneActorComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNotifyState_EarlyOutContextualAnimWindow)

UAnimNotifyState_EarlyOutContextualAnimWindow::UAnimNotifyState_EarlyOutContextualAnimWindow(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{

}

void UAnimNotifyState_EarlyOutContextualAnimWindow::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	if (MeshComp)
	{
		if (ACharacter* CharacterOwner = Cast<ACharacter>(MeshComp->GetOwner()))
		{
			if (UContextualAnimSceneActorComponent* Comp = CharacterOwner->FindComponentByClass<UContextualAnimSceneActorComponent>())
			{
				CachedSceneActorComponentMap.Add(EventReference.GetNotifyInstanceID(), Comp);
				Comp->OnEarlyOutWindowEntered();
			}
		}
	}
}

void UAnimNotifyState_EarlyOutContextualAnimWindow::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	const int32 NotifyInstanceID = EventReference.GetNotifyInstanceID();

	TWeakObjectPtr<UContextualAnimSceneActorComponent>* CachedComp = CachedSceneActorComponentMap.Find(NotifyInstanceID);
	if (CachedComp && CachedComp->IsValid())
	{
		CachedComp->Get()->OnEarlyOutWindowExited();
	}

	CachedSceneActorComponentMap.Remove(NotifyInstanceID);
}

void UAnimNotifyState_EarlyOutContextualAnimWindow::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference)
{
	if(MeshComp)
	{
		ACharacter* CharacterOwner = Cast<ACharacter>(MeshComp->GetOwner());
		if(CharacterOwner && CharacterOwner->IsLocallyControlled())
		{
			if(UCharacterMovementComponent* MoveComp = CharacterOwner->GetCharacterMovement())
			{
				if(!MoveComp->GetLastInputVector().IsNearlyZero())
				{
					TWeakObjectPtr<UContextualAnimSceneActorComponent>* CachedComp = CachedSceneActorComponentMap.Find(EventReference.GetNotifyInstanceID());
					if (CachedComp && CachedComp->IsValid())
					{
						CachedComp->Get()->EarlyOutContextualAnimScene(bStopEveryone);
					}
				}
			}
		}

	}
}

FString UAnimNotifyState_EarlyOutContextualAnimWindow::GetNotifyName_Implementation() const
{
	return FString(TEXT("Early Out Contextual Anim"));
}
