// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovieSceneScriptingChannel.h"
#include "KeyParams.h"
#include "MovieSceneTimeUnit.h"
#include "SequencerScriptingAccess.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"

#include "MovieSceneScriptingAudioTrigger.generated.h"

/**
* Exposes a key on a MetaSound trigger input of an audio section to Python/Blueprints. A trigger key has a time but no
* value: the trigger fires when playback crosses it.
*/
UCLASS(BlueprintType)
class UMovieSceneScriptingAudioTriggerKey : public UMovieSceneScriptingKey, public TMovieSceneScriptingKey<FMovieSceneAudioTriggerChannel, bool>
{
	GENERATED_BODY()
public:
	/**
	* Gets the time for this key from the owning channel.
	* @param TimeUnit	Should the time be returned in Display Rate frames (possibly with a sub-frame value) or in Tick Resolution with no sub-frame values?
	* @return			The time of this key which combines both the frame number and the sub-frame it is on. Sub-frame will be zero if you request Tick Resolution.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Get Time (Audio Trigger)"))
	virtual FFrameTime GetTime(EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate) const override { return GetTimeFromChannel(KeyHandle, OwningSequence, TimeUnit); }

	/**
	* Sets the time for this key in the owning channel. Will replace any key that already exists at that frame number in this channel.
	* @param NewFrameNumber	What frame should this key be moved to? This should be in the time unit specified by TimeUnit.
	* @param SubFrame		If using Display Rate time, what is the sub-frame this should go to? Clamped [0-1), and ignored with when TimeUnit is set to Tick Resolution.
	* @param TimeUnit		Should the NewFrameNumber be interpreted as Display Rate frames or in Tick Resolution?
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Set Time (Audio Trigger)"))
	void SetTime(const FFrameNumber& NewFrameNumber, float SubFrame = 0.f, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate)
	{
		if (!CheckScriptingAccess(true))
		{
			return;
		}
		SetTimeInChannel(KeyHandle, OwningSequence, OwningSection, NewFrameNumber, TimeUnit, SubFrame);
	}
};

/** Exposes a MetaSound trigger input channel of an audio section to Python/Blueprints. */
UCLASS(BlueprintType)
class UMovieSceneScriptingAudioTriggerChannel : public UMovieSceneScriptingChannel
{
	GENERATED_BODY()

	using Impl = TMovieSceneScriptingChannel<FMovieSceneAudioTriggerChannel, UMovieSceneScriptingAudioTriggerKey, bool>;

public:
	/** Checks the owning sequence and section, raising on failure; bRequireWritable also rejects read-only owners. */
	bool CheckScriptingAccess(bool bRequireWritable) const
	{
		return UE::SequencerScripting::CheckScriptingChannelAccess(OwningSequence.Get(), OwningSection.Get(), bRequireWritable);
	}

	/**
	* Add a trigger key to this channel, replacing any key already at that time.
	* @param	InTime			The frame this key should go on. Respects TimeUnit to determine if it is a display rate frame or a tick resolution frame.
	* @param	SubFrame		Optional [0-1) clamped sub-frame to put this key on. Ignored if TimeUnit is set to Tick Resolution.
	* @param	TimeUnit 		Is the specified InTime in Display Rate frames or Tick Resolution.
	* @return	The key that was created at the specified time.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Add Key (Audio Trigger)"))
	UMovieSceneScriptingAudioTriggerKey* AddKey(const FFrameNumber& InTime, float SubFrame = 0.f, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate)
	{
		if (!CheckScriptingAccess(true))
		{
			return nullptr;
		}
		// Every trigger key stores true; the channel needs a value only to fit the shared key templates.
		bool bTriggerValue = true;
		return Impl::AddKeyInChannel(ChannelHandle, OwningSequence, OwningSection, InTime, bTriggerValue, SubFrame, TimeUnit, EMovieSceneKeyInterpolation::Auto);
	}

	/**
	* Removes the specified key. Raises a script error if the channel is not writable or the key belongs to another channel; a null key does nothing.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Remove Key (Audio Trigger)"))
	virtual void RemoveKey(UMovieSceneScriptingKey* Key)
	{
		if (!CheckScriptingAccess(true))
		{
			return;
		}
		Impl::RemoveKeyFromChannel(ChannelHandle, Key);
	}

	/**
	* Gets all of the keys in this channel.
	* @return	An array of UMovieSceneScriptingAudioTriggerKey's contained by this channel.
	*			Returns all keys even if clipped by the owning section's boundaries or outside of the current sequence play range.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Get Keys (Audio Trigger)"))
	virtual TArray<UMovieSceneScriptingKey*> GetKeys() const override
	{
		if (!CheckScriptingAccess(false))
		{
			return {};
		}
		return Impl::GetKeysInChannel(ChannelHandle, OwningSequence, OwningSection);
	}

	/**
	* Gets the keys in this channel specified by the specific index
	* @Indices  The indices from which to get the keys from
	* @return	An array of UMovieSceneScriptingKey's contained by this channel.
	*			Returns all keys specified by the indices, even if out of range.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Get Keys By Index (Audio Trigger)"))
	virtual TArray<UMovieSceneScriptingKey*> GetKeysByIndex(const TArray<int32>& Indices) const override
	{
		if (!CheckScriptingAccess(false))
		{
			return {};
		}
		return Impl::GetKeysInChannelByIndex(ChannelHandle, OwningSequence, OwningSection, Indices);
	}

	/**
	 * Transform the keys in time in the channel by an offset, scale and pivot
	 * @param	OffsetFrame	    The amount to offset the keys by
	 * @param	Scale	        The amount to scale the keys by
	 * @param	PivotFrame	    The frame to pivot around when scaling the keys
	 * @param   ScriptingRange  The time range of the keys to transform
	 * @param	TimeUnit 		Is the specified OffsetFrame, PivotFrame, and ScriptingRange in Display Rate frames or Tick Resolution.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Transform (Audio Trigger)"))
	void Transform(FFrameNumber OffsetFrame, double Scale, FFrameNumber PivotFrame, FSequencerScriptingRange ScriptingRange, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate)
	{
		if (!CheckScriptingAccess(true))
		{
			return;
		}
		Impl::TransformKeysInChannel(ChannelHandle, OwningSequence, OwningSection, OffsetFrame, Scale, PivotFrame, ScriptingRange, TimeUnit);
	}

public:
	TWeakObjectPtr<UMovieSceneSequence> OwningSequence;
	TMovieSceneChannelHandle<FMovieSceneAudioTriggerChannel> ChannelHandle;
	TWeakObjectPtr<UMovieSceneSection> OwningSection;
};
