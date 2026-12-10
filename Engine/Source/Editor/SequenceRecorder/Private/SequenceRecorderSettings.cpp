// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequenceRecorderSettings.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "FXCommon.h"
#include "Components/LightComponent.h"
#include "SequenceRecorder.h"
#include "CineCameraComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SequenceRecorderSettings)

USequenceRecorderSettings::USequenceRecorderSettings(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bCreateLevelSequence = true;
	bImmersiveMode = false;
	SequenceLength = FAnimationRecordingSettings::DefaultMaximumLength;
	RecordingDelay = 4.0f;
	bAllowLooping = false;
	AnimationSubDirectory = TEXT("Animations");
	AudioSubDirectory = TEXT("Audio");
	AudioGain = 0.0f;
	AudioTrackName = NSLOCTEXT("SequenceRecorder", "DefaultAudioTrackName", "Recorded Audio");
	bReplaceRecordedAudio = true;
	bRecordNearbySpawnedActors = true;
	NearbyActorRecordingProximity = 5000.0f;
	bRecordWorldSettingsActor = true;
	bReduceKeys = true;
	bAutoSaveAsset = false;
	GlobalTimeDilation = 1.0f;
	bIgnoreTimeDilation = false;

	ClassesAndPropertiesToRecord.Add(FPropertiesToRecordForClass(USkeletalMeshComponent::StaticClass()));
	ClassesAndPropertiesToRecord.Add(FPropertiesToRecordForClass(UStaticMeshComponent::StaticClass()));
	if (UClass* CascadePSCClass = FCascadeTypeLookup::GetParticleSystemComponentClass())
	{
		ClassesAndPropertiesToRecord.Add(FPropertiesToRecordForClass(CascadePSCClass));
	}
	ClassesAndPropertiesToRecord.Add(FPropertiesToRecordForClass(ULightComponent::StaticClass()));
	ClassesAndPropertiesToRecord.Add(FPropertiesToRecordForClass(UCameraComponent::StaticClass()));
	ClassesAndPropertiesToRecord.Add(FPropertiesToRecordForClass(UCineCameraComponent::StaticClass()));
}

void USequenceRecorderSettings::PostEditChangeChainProperty(struct FPropertyChangedChainEvent& PropertyChangedEvent)
{
	Super::PostEditChangeChainProperty(PropertyChangedEvent);

	SaveConfig();
}
