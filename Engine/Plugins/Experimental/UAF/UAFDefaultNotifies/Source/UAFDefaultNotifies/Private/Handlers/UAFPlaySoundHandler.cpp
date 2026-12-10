// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Handlers/UAFPlaySoundHandler.h"

#include "Audio.h"
#include "AudioDevice.h"
#include "Component/AnimNextComponent.h"
#include "Components/UAFAudioComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Notifies/UAFNotify_PlaySound.h"
#include "Notify/UAFNotifyPayload.h"
#include "Sound/SoundBase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFPlaySoundHandler)

UUAFPlaySoundHandler::UUAFPlaySoundHandler(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetNotifyClass(UUAFNotify_PlaySound::StaticClass());
}

void UUAFPlaySoundHandler::HandleNotify(UAnimNotify* Notify, const FUAFNotifyPayload& Payload)
{
	const UUAFNotify_PlaySound* PlaySound = Cast<UUAFNotify_PlaySound>(Notify);
	if (PlaySound == nullptr || PlaySound->Sound == nullptr)
	{
		return;
	}

	if (!PlaySound->Sound->IsOneShot())
	{
		UE_LOGF(LogAudio, Warning, "UAF Play Sound notify tried to play a sound asset which is not a one-shot: '%ls'. Spawning suppressed.", *GetNameSafe(PlaySound->Sound));
		return;
	}

	UUAFComponent* UAFComponent = Payload.GetHostComponent();
	if (UAFComponent == nullptr)
	{
		ensureMsgf(false, TEXT("UUAFPlaySoundHandler: payload has no host UUAFComponent; the label-bound notify API requires one."));
		return;
	}

	UWorld* World = UAFComponent->GetWorld();
	if (World == nullptr || World->bIsTearingDown || !World->AllowAudioPlayback() || World->IsNetMode(NM_DedicatedServer))
	{
		return;
	}

	const bool bHasBoneBinding = PlaySound->BoneBinding.LabelReference.IsValid();

	FTransform BoneWorld = FTransform::Identity;
	const bool bResolvedBone = bHasBoneBinding && UAFComponent->GetBoneTransformWorld(PlaySound->BoneBinding, BoneWorld);

	// Construct a component so we have a component transform the audio system can support.
	FAudioDevice::FCreateComponentParams Params(World, UAFComponent->GetOwner());
	Params.AudioComponentClass = UUAFAudioComponent::StaticClass();
	Params.bPlay = false;
	if (bResolvedBone)
	{
		Params.SetLocation(BoneWorld.GetLocation());
	}

	UUAFAudioComponent* AudioComponent = Cast<UUAFAudioComponent>(FAudioDevice::CreateComponent(PlaySound->Sound, Params));
	if (AudioComponent == nullptr)
	{
		return;
	}

	AudioComponent->bAutoDestroy = true;
	AudioComponent->bAllowSpatialization = true;
	AudioComponent->SetVolumeMultiplier(PlaySound->VolumeMultiplier);
	AudioComponent->SetPitchMultiplier(PlaySound->PitchMultiplier);
	AudioComponent->SetUpdateTransformEachTick(PlaySound->bUpdateTransformEachTick);
	AudioComponent->SetBoneTarget(UAFComponent, PlaySound->BoneBinding);
	AudioComponent->Play();
}
