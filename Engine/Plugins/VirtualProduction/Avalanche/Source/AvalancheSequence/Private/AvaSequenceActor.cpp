// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaSequenceActor.h"
#include "AvaSequence.h"
#include "AvaSequencePlayer.h"
#include "AvaSequenceSubsystem.h"

AAvaSequenceActor::AAvaSequenceActor(const FObjectInitializer& InObjectInitializer)
	: Super(InObjectInitializer.SetDefaultSubobjectClass(TEXT("AnimationPlayer"), UAvaSequencePlayer::StaticClass()))
{
}

void AAvaSequenceActor::Initialize(UAvaSequence* InSequence)
{
	if (ensure(!GetSequencePlayer()->IsPlaying()))
	{
		LevelSequenceAsset = InSequence;
		InitSequencePlayer(InSequence);
	}
}

void AAvaSequenceActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	InitSequencePlayer(Cast<UAvaSequence>(LevelSequenceAsset));
}

void AAvaSequenceActor::InitSequencePlayer(UAvaSequence* InSequence)
{
	if (!InSequence)
	{
		return;
	}

	ULevel* Level = GetLevel();
	if (!Level)
	{
		return;
	}

	UAvaSequencePlayer* Player = Cast<UAvaSequencePlayer>(GetSequencePlayer());
	if (!Player)
	{
		return;
	}

	UAvaSequenceSubsystem* SequenceSubsystem = UAvaSequenceSubsystem::Get(this);
	if (!SequenceSubsystem)
	{
		return;
	}

	IAvaSequencePlaybackObject* PlaybackObject = SequenceSubsystem->FindPlaybackObject(Level);
	if (!PlaybackObject)
	{
		return;
	}

	Player->InitSequence(InSequence, PlaybackObject, Level, CameraSettings);
}
