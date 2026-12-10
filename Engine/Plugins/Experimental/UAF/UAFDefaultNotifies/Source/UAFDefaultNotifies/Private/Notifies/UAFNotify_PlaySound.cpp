// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Notifies/UAFNotify_PlaySound.h"

#include "Handlers/UAFPlaySoundHandler.h"
#include "Sound/SoundBase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFNotify_PlaySound)

UUAFNotify_PlaySound::UUAFNotify_PlaySound(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Handler = GetMutableDefault<UUAFPlaySoundHandler>();

#if WITH_EDITORONLY_DATA
	NotifyColor = FColor(150, 110, 200, 255);
#endif
}

FString UUAFNotify_PlaySound::GetNotifyName_Implementation() const
{
	if (Sound != nullptr)
	{
		return Sound->GetName();
	}
	return Super::GetNotifyName_Implementation();
}
