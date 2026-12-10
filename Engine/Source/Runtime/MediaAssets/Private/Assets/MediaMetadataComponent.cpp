// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaMetadataComponent.h"

#include "Containers/StringConv.h"
#include "GameFramework/Actor.h"
#include "IMediaAssetsModule.h"
#include "IMediaBinarySample.h"
#include "MediaPlayer.h"
#include "MediaPlayerFacade.h"
#include "Modules/ModuleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MediaMetadataComponent)

namespace UE::MediaAssets::Private
{
	/** Bounds the queue so a player producing metadata faster than the game ticks cannot grow it without limit. */
	constexpr int32 MaxQueuedMetadataSamples = 32;
}

UMediaMetadataComponent::UMediaMetadataComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;

	// Activate enables it, so a component that is not active does not register with its player.
	PrimaryComponentTick.bStartWithTickEnabled = false;

	// Media keeps playing while the game is paused, so its metadata keeps being delivered rather than going stale in the queue.
	PrimaryComponentTick.bTickEvenWhenPaused = true;

	// Media Plate previews playback in the editor, so metadata is received there too.
	bTickInEditor = true;
	bAutoActivate = true;
}

UMediaPlayer* UMediaMetadataComponent::GetMediaPlayer() const
{
	if (bHasOverridePlayer)
	{
		return OverridePlayer.Get();
	}

	// Read when needed rather than copied, so loading, editing, undo and reconstruction need no special handling.
	if (MediaPlayer)
	{
		return MediaPlayer;
	}

	// Asked rather than given, so components added or rebuilt after the actor's player was set up still find it.
	IMediaAssetsModule* MediaAssetsModule = FModuleManager::GetModulePtr<IMediaAssetsModule>("MediaAssets");
	AActor* Owner = GetOwner();
	UObject* PlayerProxy = nullptr;
	return (MediaAssetsModule && Owner) ? MediaAssetsModule->GetPlayerFromObject(Owner, PlayerProxy) : nullptr;
}

void UMediaMetadataComponent::SetMediaPlayer(UMediaPlayer* InMediaPlayer)
{
	const UMediaPlayer* PreviousPlayer = GetMediaPlayer();

	OverridePlayer = InMediaPlayer;
	bHasOverridePlayer = true;

	if (GetMediaPlayer() != PreviousPlayer)
	{
		ReleaseSampleQueue();
	}
}


FString UMediaMetadataComponent::GetSampleDataAsString(const FMediaMetadataSample& Sample)
{
	const FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(Sample.Data.GetData()), Sample.Data.Num());
	return FString::ConstructFromPtrSize(Text.Get(), Text.Length());
}

void UMediaMetadataComponent::ConvertSample(IMediaBinarySample& InSample, FMediaMetadataSample& OutSample)
{
	const uint32 Size = InSample.GetSize();
	const void* Data = InSample.GetData();

	OutSample.Data.Reset(Size);

	if (Data != nullptr && Size > 0)
	{
		OutSample.Data.Append(static_cast<const uint8*>(Data), Size);
	}

	OutSample.Time = InSample.GetTime().Time;
	OutSample.TypeId = InSample.GetGUID();

	const TOptional<FTimecode> SampleTimecode = InSample.GetTimecode();
	OutSample.bHasTimecode = SampleTimecode.IsSet();
	OutSample.Timecode = SampleTimecode.Get(FTimecode());
}

void UMediaMetadataComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	UpdateSampleQueue();
	BroadcastQueuedSamples();
}

void UMediaMetadataComponent::OnUnregister()
{
	ReleaseSampleQueue();

	Super::OnUnregister();
}

void UMediaMetadataComponent::Deactivate()
{
	// Otherwise the facade keeps filling the queue, and reactivating broadcasts what arrived while inactive.
	ReleaseSampleQueue();

	Super::Deactivate();
}

void UMediaMetadataComponent::ReleaseSampleQueue()
{
	SampleQueue.Reset();
	RegisteredFacade.Reset();
}

void UMediaMetadataComponent::UpdateSampleQueue()
{
	// Without a listener there is nothing to deliver, so no queue is registered and no player is looked up.
	if (!OnSampleReceived.IsBound())
	{
		ReleaseSampleQueue();
		return;
	}

	UMediaPlayer* Player = GetMediaPlayer();
	if (Player == nullptr)
	{
		ReleaseSampleQueue();
		return;
	}

	const TSharedRef<FMediaPlayerFacade, ESPMode::ThreadSafe> Facade = Player->GetPlayerFacade();

	if (SampleQueue.IsValid() && RegisteredFacade.Pin().Get() == &Facade.Get())
	{
		return;
	}

	SampleQueue = MakeShared<FMediaBinarySampleQueue, ESPMode::ThreadSafe>(UE::MediaAssets::Private::MaxQueuedMetadataSamples);
	Facade->AddMetadataSampleSink(SampleQueue.ToSharedRef());
	RegisteredFacade = Facade;
}

void UMediaMetadataComponent::BroadcastQueuedSamples()
{
	const TSharedPtr<FMediaBinarySampleQueue, ESPMode::ThreadSafe> Queue = SampleQueue;
	if (!Queue.IsValid())
	{
		return;
	}

	// Drained even if the last listener unbinds during the broadcast, because the facade drops new samples while the queue is full.
	TSharedPtr<IMediaBinarySample, ESPMode::ThreadSafe> Sample;
	FMediaMetadataSample ConvertedSample;

	// A listener can change the player or unregister the component, which replaces the queue. The rest of the
	// old queue belongs to the previous player, so stop there.
	while (SampleQueue == Queue && Queue->Dequeue(Sample))
	{
		if (Sample.IsValid() && OnSampleReceived.IsBound())
		{
			ConvertSample(*Sample, ConvertedSample);
			OnSampleReceived.Broadcast(this, ConvertedSample);
		}
	}
}
