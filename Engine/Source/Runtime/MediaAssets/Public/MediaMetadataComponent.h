// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Components/ActorComponent.h"
#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "MediaSampleQueue.h"
#include "Misc/Guid.h"
#include "Misc/Timecode.h"
#include "Misc/Timespan.h"
#include "Templates/SharedPointer.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "MediaMetadataComponent.generated.h"

class FMediaPlayerFacade;
class IMediaBinarySample;
class UMediaMetadataComponent;
class UMediaPlayer;

/**
 * A metadata sample received from a media player.
 *
 * The payload is reported as raw bytes because its format depends on the producer. Use TypeId to decide how to
 * interpret Data.
 */
USTRUCT(BlueprintType)
struct FMediaMetadataSample
{
	GENERATED_BODY()

	/** The payload, as delivered by the player. */
	UPROPERTY(BlueprintReadOnly, Category = "Media|MediaMetadataComponent")
	TArray<uint8> Data;

	/** Sample time in the player's local clock. */
	UPROPERTY(BlueprintReadOnly, Category = "Media|MediaMetadataComponent")
	FTimespan Time;

	/** Only meaningful when bHasTimecode is true; not every producer supplies one. */
	UPROPERTY(BlueprintReadOnly, Category = "Media|MediaMetadataComponent")
	FTimecode Timecode;

	UPROPERTY(BlueprintReadOnly, Category = "Media|MediaMetadataComponent")
	bool bHasTimecode = false;

	/** Identifies the payload format, as declared by the producer. Invalid when the producer did not declare one. */
	UPROPERTY(BlueprintReadOnly, Category = "Media|MediaMetadataComponent")
	FGuid TypeId;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnMediaMetadataSampleReceived, UMediaMetadataComponent*, Component, const FMediaMetadataSample&, Sample);

/**
 * Delivers the metadata samples of a media player to Blueprint.
 *
 * Attach it to an actor driving a UMediaPlayer, in the same way UMediaSoundComponent is used for audio. Without a
 * player set, it receives from the player of the actor it is on, if that actor provides one. Players may only deliver
 * metadata while a metadata track is selected, so select one when opening the player with options.
 */
UCLASS(ClassGroup = Media, editinlinenew, meta = (BlueprintSpawnableComponent), MinimalAPI)
class UMediaMetadataComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	MEDIAASSETS_API UMediaMetadataComponent(const FObjectInitializer& ObjectInitializer);

	/**
	 * Broadcast on the game thread for each metadata sample received while the component is active and something is bound
	 * to this event, in the order the samples arrived. The number of samples kept between two ticks is limited; later
	 * ones are dropped. The event passes this component, so one handler bound to several components can tell them apart.
	 */
	UPROPERTY(BlueprintAssignable, Category = "Media|MediaMetadataComponent")
	FOnMediaMetadataSampleReceived OnSampleReceived;

	/**
	 * Get the media player this component receives metadata from: the one given to SetMediaPlayer if any, otherwise
	 * the Media Player property, otherwise the player of the actor it is on, if that actor provides one.
	 *
	 * @see SetMediaPlayer
	 */
	UFUNCTION(BlueprintCallable, Category = "Media|MediaMetadataComponent")
	MEDIAASSETS_API UMediaPlayer* GetMediaPlayer() const;

	/**
	 * Set the media player this component receives metadata from, at run time, in place of the Media Player property
	 * and of the player of the actor it is on.
	 *
	 * Any samples still queued from the previous player are discarded. The component does not keep the player alive.
	 *
	 * @param InMediaPlayer The player to receive from, or nullptr to stop receiving.
	 * @see GetMediaPlayer
	 */
	UFUNCTION(BlueprintCallable, Category = "Media|MediaMetadataComponent")
	MEDIAASSETS_API void SetMediaPlayer(UMediaPlayer* InMediaPlayer);

	/** Decodes the payload of a sample as UTF-8 text, for producers that send text. */
	UFUNCTION(BlueprintPure, Category = "Media|MediaMetadataComponent", meta = (DisplayName = "Get Metadata Sample As String"))
	static MEDIAASSETS_API FString GetSampleDataAsString(const FMediaMetadataSample& Sample);

	/** Fills OutSample from a player sample. Exposed for testing the conversion without a player. */
	static MEDIAASSETS_API void ConvertSample(IMediaBinarySample& InSample, FMediaMetadataSample& OutSample);

	//~ Begin UActorComponent
	MEDIAASSETS_API virtual void Deactivate() override;
	//~ End UActorComponent

protected:
	//~ Begin UActorComponent
	MEDIAASSETS_API virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	MEDIAASSETS_API virtual void OnUnregister() override;
	//~ End UActorComponent

	/**
	 * The media player asset whose metadata is received.
	 *
	 * This property is meant for design-time convenience. To change the media player at run time, use SetMediaPlayer.
	 *
	 * @see SetMediaPlayer
	 */
	UPROPERTY(EditAnywhere, Category = "Media")
	TObjectPtr<UMediaPlayer> MediaPlayer;

private:
	/** Registers the sample queue with the current player, replacing it when the player changed. */
	void UpdateSampleQueue();

	/** Broadcasts everything currently queued. */
	void BroadcastQueuedSamples();

	/** Stops receiving from the current player, discarding what is queued. */
	void ReleaseSampleQueue();

	/** The player given to SetMediaPlayer. Used while bHasOverridePlayer is set, even when null. Not saved. */
	TWeakObjectPtr<UMediaPlayer> OverridePlayer;
	bool bHasOverridePlayer = false;

	TSharedPtr<FMediaBinarySampleQueue, ESPMode::ThreadSafe> SampleQueue;

	/** The facade SampleQueue is registered with, used to detect that the player changed underneath us. */
	TWeakPtr<FMediaPlayerFacade, ESPMode::ThreadSafe> RegisteredFacade;
};
