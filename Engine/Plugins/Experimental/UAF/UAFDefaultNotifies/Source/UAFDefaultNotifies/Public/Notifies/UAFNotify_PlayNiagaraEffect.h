// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Notify/UAFAnimNotify.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"
#include "UAFNotify_PlayNiagaraEffect.generated.h"

#define UE_API UAFDEFAULTNOTIFIES_API

class UNiagaraSystem;

/** Same as AnimNotify_PlayNiagaraEffect. But uses notify handlers & supports abstract skeleton label bindings. */
UCLASS(MinimalAPI, Blueprintable, Const, hidecategories=Object, collapsecategories, meta=(DisplayName="UAF Play Niagara Particle Effect"))
class UUAFNotify_PlayNiagaraEffect : public UUAFAnimNotify
{
	GENERATED_BODY()

public:
	UE_API UUAFNotify_PlayNiagaraEffect(const FObjectInitializer& ObjectInitializer);

	//~ Begin UAnimNotify interface
	UE_API virtual FString GetNotifyName_Implementation() const override;
	//~ End UAnimNotify interface

	// Niagara System to Spawn
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AnimNotify", meta=(DisplayName="Niagara System"))
	TObjectPtr<UNiagaraSystem> Template;

	// Location offset from the bone
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AnimNotify")
	FVector LocationOffset = FVector::ZeroVector;

	// Rotation offset from the bone
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AnimNotify")
	FRotator RotationOffset = FRotator::ZeroRotator;

	// Scale to spawn the Niagara system at
	UPROPERTY(EditAnywhere, Category="AnimNotify")
	FVector Scale = FVector(1.f);

	// Whether or not we are in absolute scale mode
	UPROPERTY(EditAnywhere, AdvancedDisplay, Category="AnimNotify")
	bool bAbsoluteScale = false;

	// Bone transform label to attach the effect to
	UPROPERTY(EditAnywhere, Category="AnimNotify")
	FUAFBoneTransformLabelBinding BoneBinding;

	// When false, the spawned effect keeps simulating but stays at its spawn location.
	UPROPERTY(EditAnywhere, Category="AnimNotify")
	bool bUpdateTransformEachTick = true;
};

#undef UE_API
