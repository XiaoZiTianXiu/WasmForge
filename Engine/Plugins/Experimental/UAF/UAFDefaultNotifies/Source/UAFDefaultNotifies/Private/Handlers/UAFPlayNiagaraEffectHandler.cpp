// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Handlers/UAFPlayNiagaraEffectHandler.h"

#include "Component/AnimNextComponent.h"
#include "Components/UAFNiagaraComponent.h"
#include "Engine/World.h"
#include "EngineLogs.h"
#include "GameFramework/Actor.h"
#include "Misc/App.h"
#include "NiagaraSystem.h"
#include "Notifies/UAFNotify_PlayNiagaraEffect.h"
#include "Notify/UAFNotifyPayload.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFPlayNiagaraEffectHandler)

UUAFPlayNiagaraEffectHandler::UUAFPlayNiagaraEffectHandler(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetNotifyClass(UUAFNotify_PlayNiagaraEffect::StaticClass());
}

void UUAFPlayNiagaraEffectHandler::HandleNotify(UAnimNotify* Notify, const FUAFNotifyPayload& Payload)
{
	if (!FApp::CanEverRender())
	{
		return;
	}

	const UUAFNotify_PlayNiagaraEffect* Effect = Cast<UUAFNotify_PlayNiagaraEffect>(Notify);
	if (Effect == nullptr || Effect->Template == nullptr)
	{
		return;
	}

	if (Effect->Template->IsLooping())
	{
		UE_LOGF(LogAnimation, Warning, "UAF Play Niagara Particle Effect notify tried to spawn a looping system: '%ls'. Spawning suppressed.", *GetNameSafe(Effect->Template));
		return;
	}

	UUAFComponent* UAFComponent = Payload.GetHostComponent();
	if (UAFComponent == nullptr)
	{
		ensureMsgf(false, TEXT("UUAFPlayNiagaraEffectHandler: payload has no host UUAFComponent; the label-bound notify API requires one."));
		return;
	}

	UWorld* World = UAFComponent->GetWorld();
	if (World == nullptr || World->bIsTearingDown || World->IsNetMode(NM_DedicatedServer))
	{
		return;
	}

	// Construct a component so we have a component transform the Niagara can support (Mirrors UNiagaraFunctionLibrary::CreateNiagaraSystem).
	AActor* OwningActor = UAFComponent->GetOwner();
	UUAFNiagaraComponent* NiagaraComponent = NewObject<UUAFNiagaraComponent>(OwningActor ? static_cast<UObject*>(OwningActor) : static_cast<UObject*>(World), NAME_None, RF_Transient);
	NiagaraComponent->SetAsset(Effect->Template);
	NiagaraComponent->bAutoActivate = false;
	NiagaraComponent->SetAutoDestroy(true);
	NiagaraComponent->bAllowAnyoneToDestroyMe = true;
	NiagaraComponent->SetVisibleInRayTracing(false);

	// Force solo so we tick outside of the batched Niagara ticking.
	// @TODO: Once Niagara can resolve UAF Bone Labels into transforms. We can disable this.
	NiagaraComponent->SetForceSolo(true);
	NiagaraComponent->SetUsingAbsoluteScale(Effect->bAbsoluteScale);
	NiagaraComponent->SetRelativeScale3D_Direct(Effect->Scale);
	NiagaraComponent->RegisterComponentWithWorld(World);
	NiagaraComponent->SetUpdateTransformEachTick(Effect->bUpdateTransformEachTick);
	NiagaraComponent->SetBoneTarget(UAFComponent, Effect->BoneBinding, FTransform(Effect->RotationOffset.Quaternion(), Effect->LocationOffset));
	NiagaraComponent->Activate(true);
}
