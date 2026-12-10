// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Notify/UAFAnimNotify.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"
#include "UAFNotify_PlaySound.generated.h"

#define UE_API UAFDEFAULTNOTIFIES_API

class USoundBase;

/** Same as AnimNotify_PlaySound. But uses notify handlers & supports abstract skeleton label bindings. */
UCLASS(MinimalAPI, Blueprintable, Const, hidecategories=Object, collapsecategories, meta=(DisplayName="UAF Play Sound"))
class UUAFNotify_PlaySound : public UUAFAnimNotify
{
	GENERATED_BODY()

public:
	UE_API UUAFNotify_PlaySound(const FObjectInitializer& ObjectInitializer);

	//~ Begin UAnimNotify interface
	UE_API virtual FString GetNotifyName_Implementation() const override;
	//~ End UAnimNotify interface

	// Sound to Play
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AnimNotify", meta=(ExposeOnSpawn=true))
	TObjectPtr<USoundBase> Sound;

	// Volume Multiplier
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AnimNotify", meta=(ExposeOnSpawn=true))
	float VolumeMultiplier = 1.f;

	// Pitch Multiplier
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AnimNotify", meta=(ExposeOnSpawn=true))
	float PitchMultiplier = 1.f;

	// Bone transform label to attach sound to
	UPROPERTY(EditAnywhere, Category="AnimNotify")
	FUAFBoneTransformLabelBinding BoneBinding;

	// When false, the spawned sound keeps playing but stays at its spawn location.
	UPROPERTY(EditAnywhere, Category="AnimNotify")
	bool bUpdateTransformEachTick = true;
};

#undef UE_API
