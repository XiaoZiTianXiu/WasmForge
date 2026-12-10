// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovieSceneScriptingChannel.h"
#include "KeyParams.h"
#include "MovieSceneTimeUnit.h"
#include "SequencerScriptingAccess.h"
#include "Channels/MovieSceneCameraShakeSourceTriggerChannel.h"

#include "MovieSceneScriptingCameraShakeSourceTrigger.generated.h"

/**
 * Exposes a Camera Shake Source Trigger key to Python.
 * Stores a reference to the data so changes to this class are forwarded onto the underlying data structures.
 */
UCLASS(BlueprintType)
class UMovieSceneScriptingCameraShakeSourceTriggerKey : public UMovieSceneScriptingKey, public TMovieSceneScriptingKey<FMovieSceneCameraShakeSourceTriggerChannel, FMovieSceneCameraShakeSourceTrigger>
{
	GENERATED_BODY()
public:
	/**
	 * Gets the time for this key from the owning channel.
	 * @param TimeUnit	Should the time be returned in Display Rate frames (possibly with a sub-frame value) or in Tick Resolution with no sub-frame values?
	 * @return			The time of this key which combines both the frame number and the sub-frame it is on. Sub-frame will be zero if you request Tick Resolution.
	 */
	UFUNCTION(meta = (PythonCallable))
	virtual FFrameTime GetTime(EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate) const override { return GetTimeFromChannel(KeyHandle, OwningSequence, TimeUnit); }

	/**
	 * Sets the time for this key in the owning channel. Will replace any key that already exists at that frame number in this channel.
	 * @param NewFrameNumber	What frame should this key be moved to? This should be in the time unit specified by TimeUnit.
	 * @param SubFrame		If using Display Rate time, what is the sub-frame this should go to? Clamped [0-1), and ignored with when TimeUnit is set to Tick Resolution.
	 * @param TimeUnit		Should the NewFrameNumber be interpreted as Display Rate frames or in Tick Resolution?
	 */
	UFUNCTION(meta = (PythonCallable))
	void SetTime(const FFrameNumber& NewFrameNumber, float SubFrame = 0.f, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate)
	{
		if (!CheckScriptingAccess(true))
		{
			return;
		}
		SetTimeInChannel(KeyHandle, OwningSequence, OwningSection, NewFrameNumber, TimeUnit, SubFrame);
	}

	/** Gets the shake this key triggers. Raises a script error if the shake class is hidden in this editor. */
	UFUNCTION(meta = (PythonCallable))
	FMovieSceneCameraShakeSourceTrigger GetValue() const
	{
		const FMovieSceneCameraShakeSourceTrigger Value = GetUncheckedValue();
		FString AccessError;
		if (!UE::SequencerScripting::IsAssetAccessibleForScripting(Value.ShakeClass.Get(), false, AccessError))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The shake class of this key is not visible in this editor"));
			return FMovieSceneCameraShakeSourceTrigger();
		}
		return Value;
	}

	/** The key's value without the visibility check on its shake class; the caller must not expose a hidden class. */
	FMovieSceneCameraShakeSourceTrigger GetUncheckedValue() const
	{
		return GetValueFromChannel(KeyHandle);
	}

	/** Sets the shake this key triggers. Raises a script error if the shake class is not visible or may not be referenced from this sequence. */
	UFUNCTION(meta = (PythonCallable))
	void SetValue(const FMovieSceneCameraShakeSourceTrigger& InNewValue)
	{
		if (!CheckScriptingAccess(true) || !UE::SequencerScripting::CheckAssetReferenceForScripting(OwningSection.Get(), InNewValue.ShakeClass.Get()))
		{
			return;
		}
		SetValueInChannel(KeyHandle, OwningSection, InNewValue);
	}
};

/** Exposes the trigger channel of a Camera Shake Source Trigger section to Python. The channel has no default value. */
UCLASS(BlueprintType)
class UMovieSceneScriptingCameraShakeSourceTriggerChannel : public UMovieSceneScriptingChannel
{
	GENERATED_BODY()

	using Impl = TMovieSceneScriptingChannel<FMovieSceneCameraShakeSourceTriggerChannel, UMovieSceneScriptingCameraShakeSourceTriggerKey, FMovieSceneCameraShakeSourceTrigger>;

public:
	/** Checks the owning sequence and section, raising on failure; bRequireWritable also rejects read-only owners. */
	bool CheckScriptingAccess(bool bRequireWritable) const
	{
		return UE::SequencerScripting::CheckScriptingChannelAccess(OwningSequence.Get(), OwningSection.Get(), bRequireWritable);
	}

	/**
	 * Add a key that triggers NewValue's shake at InTime and return it. Raises a script error if the shake class is not
	 * visible or may not be referenced from this sequence.
	 * @param	InTime			The frame this key should go on. Respects TimeUnit to determine if it is a display rate frame or a tick resolution frame.
	 * @param	NewValue		The shake class, scale and play space to trigger.
	 * @param	SubFrame		Optional [0-1) clamped sub-frame to put this key on. Ignored if TimeUnit is set to Tick Resolution.
	 * @param	TimeUnit 		Is the specified InTime in Display Rate frames or Tick Resolution.
	 */
	UFUNCTION(meta = (PythonCallable))
	UMovieSceneScriptingCameraShakeSourceTriggerKey* AddKey(const FFrameNumber& InTime, FMovieSceneCameraShakeSourceTrigger NewValue, float SubFrame = 0.f, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate)
	{
		if (!CheckScriptingAccess(true) || !UE::SequencerScripting::CheckAssetReferenceForScripting(OwningSection.Get(), NewValue.ShakeClass.Get()))
		{
			return nullptr;
		}
		return Impl::AddKeyInChannel(ChannelHandle, OwningSequence, OwningSection, InTime, NewValue, SubFrame, TimeUnit, EMovieSceneKeyInterpolation::Auto);
	}

	/** Removes the specified key. Raises a script error if the channel is not writable or the key belongs to another channel; a null key does nothing. */
	UFUNCTION(meta = (PythonCallable))
	virtual void RemoveKey(UMovieSceneScriptingKey* Key)
	{
		if (!CheckScriptingAccess(true))
		{
			return;
		}
		Impl::RemoveKeyFromChannel(ChannelHandle, Key);
	}

	/** Gets all of the keys in this channel, including keys outside the section or playback range. */
	UFUNCTION(meta = (PythonCallable))
	virtual TArray<UMovieSceneScriptingKey*> GetKeys() const override
	{
		if (!CheckScriptingAccess(false))
		{
			return {};
		}
		return Impl::GetKeysInChannel(ChannelHandle, OwningSequence, OwningSection);
	}

	/** Gets the keys at the given indices, in order. */
	UFUNCTION(meta = (PythonCallable))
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
	UFUNCTION(meta = (PythonCallable))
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
	TMovieSceneChannelHandle<FMovieSceneCameraShakeSourceTriggerChannel> ChannelHandle;
	TWeakObjectPtr<UMovieSceneSection> OwningSection;
};
