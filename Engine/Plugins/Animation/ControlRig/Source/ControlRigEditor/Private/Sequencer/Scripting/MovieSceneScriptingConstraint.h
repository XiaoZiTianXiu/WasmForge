// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Sections/MovieSceneConstrainedSection.h"
#include "ConstraintChannel.h"
#include "MovieSceneScriptingChannel.h"
#include "SequencerScriptingAccess.h"
#include "KeyParams.h"
#include "MovieSceneTimeUnit.h"

#include "MovieSceneScriptingConstraint.generated.h"

class UMovieSceneScriptingChannel;
class UMovieSceneScriptingKey;
template <typename ChannelType, typename ScriptingKeyType, typename ScriptingKeyValueType> struct TMovieSceneScriptingChannel;

/**
* Exposes a constraint channel key (the constraint's active state at a time) to Python/Blueprints.
* Stores a reference to the data so changes to this class are forwarded onto the underlying data structures.
* Edits through this key change the raw key only and do not compensate the constrained animation; use
* ControlRigSequencerLibrary.SetConstraintActiveKey for a compensated key, or Compensate after moving or deleting keys.
*/
UCLASS(BlueprintType)
class UMovieSceneScriptingConstraintChannelKey : public UMovieSceneScriptingKey, public TMovieSceneScriptingKey<FMovieSceneConstraintChannel, bool>
{
	GENERATED_BODY()
public:
	/**
	* Gets the time for this key from the owning channel.
	* @param TimeUnit	Should the time be returned in Display Rate frames (possibly with a sub-frame value) or in Tick Resolution with no sub-frame values?
	* @return			The time of this key which combines both the frame number and the sub-frame it is on. Sub-frame will be zero if you request Tick Resolution.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Get Time (Constraint Key)"))
	virtual FFrameTime GetTime(EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate) const override { return GetTimeFromChannel(KeyHandle, OwningSequence, TimeUnit); }

	/**
	* Sets the time for this key in the owning channel without compensation. Will replace any key that already exists at that frame number in this channel.
	* Raises a script error if the owning sequence or section is missing, inaccessible, or not writable.
	* @param NewFrameNumber	What frame should this key be moved to? This should be in the time unit specified by TimeUnit.
	* @param SubFrame		If using Display Rate time, what is the sub-frame this should go to? Clamped [0-1), and ignored with when TimeUnit is set to Tick Resolution.
	* @param TimeUnit		Should the NewFrameNumber be interpreted as Display Rate frames or in Tick Resolution?
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Set Time (Constraint Key)"))
	void SetTime(const FFrameNumber& NewFrameNumber, float SubFrame = 0.f, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate)
	{
		if (!CheckScriptingAccess(true))
		{
			return;
		}
		SetTimeInChannel(KeyHandle, OwningSequence, OwningSection, NewFrameNumber, TimeUnit, SubFrame);
	}

	/**
	* Gets the value for this key from the owning channel.
	* @return	True if the constraint is active from this key's time, false if it is inactive.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Get Value (Constraint Key)"))
	bool GetValue() const
	{
		bool Value = GetValueFromChannel(KeyHandle);
		return Value;
	}

	/**
	* Sets the constraint's active state for this key without compensation, reflecting it in the owning channel.
	* Raises a script error if the owning sequence or section is missing, inaccessible, or not writable.
	* @param InNewValue	True to make the constraint active from this key's time, false to make it inactive
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Set Value (Constraint Key)"))
	void SetValue(const bool& InNewValue)
	{
		if (!CheckScriptingAccess(true))
		{
			return;
		}
		SetValueInChannel(KeyHandle, OwningSection, InNewValue);
	}
};

/**
* Exposes a constraint's active-state channel to Python/Blueprints.
* Keys added or changed here are raw keys with no compensation. ControlRigSequencerLibrary.SetConstraintActiveKey keys with compensation;
* after other edits (including MoveConstraintKey and DeleteConstraintKey) call Compensate to keep the constrained object's world motion unchanged.
*/
UCLASS(BlueprintType)
class UMovieSceneScriptingConstraintChannel : public UMovieSceneScriptingChannel
{
	GENERATED_BODY()

	using Impl = TMovieSceneScriptingChannel<FMovieSceneConstraintChannel, UMovieSceneScriptingConstraintChannelKey, bool>;

public:
	/** Checks the owning sequence and section, raising on failure; bRequireWritable also rejects read-only owners. */
	bool CheckScriptingAccess(bool bRequireWritable) const
	{
		return UE::SequencerScripting::CheckScriptingChannelAccess(OwningSequence.Get(), OwningSection.Get(), bRequireWritable);
	}

	/**
	* Add a raw active-state key to this channel without compensation. This initializes a new key and returns a reference to it.
	* Raises a script error and returns null if the owning sequence or section is missing, inaccessible, or not writable.
	* @param	InTime			The frame this key should go on. Respects TimeUnit to determine if it is a display rate frame or a tick resolution frame.
	* @param	NewValue		True to make the constraint active from InTime, false to make it inactive.
	* @param	SubFrame		Optional [0-1) clamped sub-frame to put this key on. Ignored if TimeUnit is set to Tick Resolution.
	* @param	TimeUnit 		Is the specified InTime in Display Rate frames or Tick Resolution.
	* @return	The key that was created with the specified values at the specified time.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Add Key (Constraint Key)"))
	UMovieSceneScriptingConstraintChannelKey* AddKey(const FFrameNumber InTime, bool NewValue, float SubFrame = 0.f, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate)
	{
		if (!CheckScriptingAccess(true))
		{
			return nullptr;
		}
		return Impl::AddKeyInChannel(ChannelHandle, OwningSequence, OwningSection, InTime, NewValue, SubFrame, TimeUnit, EMovieSceneKeyInterpolation::Auto);
	}

	/**
	* Removes the specified key without compensation. Raises a script error if the channel is not writable or the key belongs to another channel; a null key does nothing.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Remove Key (Constraint Key)"))
	virtual void RemoveKey(UMovieSceneScriptingKey* Key)
	{
		if (!CheckScriptingAccess(true))
		{
			return;
		}
		Impl::RemoveKeyFromChannel(ChannelHandle, Key);
	}

	/**
	* Gets all of the keys in this channel. Raises a script error and returns none if the owning sequence or section is missing or inaccessible.
	* @return	An array of UMovieSceneScriptingConstraintChannelKeys contained by this channel.
	*			Returns all keys even if clipped by the owning section's boundaries or outside of the current sequence play range.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Get Keys (Constraint Key)"))
	virtual TArray<UMovieSceneScriptingKey*> GetKeys() const override
	{
		if (!CheckScriptingAccess(false))
		{
			return {};
		}
		return Impl::GetKeysInChannel(ChannelHandle, OwningSequence, OwningSection);
	}

	/**
	* Gets the keys in this channel specified by the specific index. Raises a script error and returns none if the owning sequence or section is missing or inaccessible.
	* @param	Indices	The indices from which to get the keys from
	* @return	An array of UMovieSceneScriptingKey's contained by this channel.
	*			Returns all keys specified by the indices, even if out of range.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Get Keys By Index (Constraint Key)"))
	virtual TArray<UMovieSceneScriptingKey*> GetKeysByIndex(const TArray<int32>& Indices) const override
	{
		if (!CheckScriptingAccess(false))
		{
			return {};
		}
		return Impl::GetKeysInChannelByIndex(ChannelHandle, OwningSequence, OwningSection, Indices);
	}

	/**
	* Gets baked keys in this channel. Raises a script error and returns none if the owning sequence or section is missing or inaccessible.
	* @return	An array of values contained by this channel.
	*			Returns baked keys in the specified range.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Evaluate Keys (Constraint Key)"))
	TArray<bool> EvaluateKeys(FSequencerScriptingRange Range, FFrameRate FrameRate) const
	{
		if (!CheckScriptingAccess(false))
		{
			return {};
		}
		return Impl::EvaluateKeysInChannel(ChannelHandle, OwningSequence, Range, FrameRate);
	}

	/**
	* Set this channel's default value that should be used when no keys are present.
	* Sets bHasDefaultValue to true automatically. Raises a script error if the channel is not writable.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Set Default (Constraint Key)"))
	void SetDefault(bool InDefaultValue)
	{
		if (!CheckScriptingAccess(true))
		{
			return;
		}
		bool ReferenceKey = bool(InDefaultValue);
		Impl::SetDefaultInChannel(ChannelHandle, OwningSequence, OwningSection, ReferenceKey);
	}


	/**
	* Get this channel's default value that will be used when no keys are present. Only a valid
	* value when HasDefault() returns true; otherwise returns false.
	* Raises a script error if the owning sequence or section is missing or inaccessible.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Get Default (Constraint Key)"))
	bool GetDefault() const
	{
		if (!CheckScriptingAccess(false))
		{
			return false;
		}
		TOptional<bool> DefaultValue = Impl::GetDefaultFromChannel(ChannelHandle);
		return DefaultValue.IsSet() ? DefaultValue.GetValue() : bool();
	}

	/**
	* Remove this channel's default value causing the channel to have no effect where no keys are present.
	* Raises a script error if the channel is not writable.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Remove Default (Constraint Key)"))
	void RemoveDefault()
	{
		if (!CheckScriptingAccess(true))
		{
			return;
		}
		FMovieSceneConstraintChannel* Channel = ChannelHandle.Get();
		if (!Channel)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("RemoveDefault: The constraint channel is no longer valid"));
			return;
		}

		OwningSection->Modify();
		Channel->ClearDefault();

#if WITH_EDITOR
		const FMovieSceneChannelMetaData* MetaData = ChannelHandle.GetMetaData();
		if (MetaData && OwningSequence->GetMovieScene())
		{
			TArray<FFrameNumber> Frames;
			OwningSequence->GetMovieScene()->OnChannelChangedWithTime().Broadcast(Frames, MetaData, OwningSection.Get());
		}
#endif
	}

	/**
	* @return Does this channel have a default value set? Raises a script error and returns false if the owning sequence or section is missing or inaccessible.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Has Default (Constraint Key)"))
	bool HasDefault() const
	{
		if (!CheckScriptingAccess(false))
		{
			return false;
		}
		TOptional<bool> DefaultValue = Impl::GetDefaultFromChannel(ChannelHandle);
		return DefaultValue.IsSet();
	}

	/**
	 * Transform the keys in time in the channel by an offset, scale and pivot, without compensation.
	 * Raises a script error if the channel is not writable.
	 * @param	OffsetFrame	    The amount to offset the keys by
	 * @param	Scale	        The amount to scale the keys by
	 * @param	PivotFrame	    The frame to pivot around when scaling the keys
	 * @param   ScriptingRange  The time range of the keys to transform
	 * @param	TimeUnit 		Is the specified OffsetFrame, PivotFrame, and ScriptingRange in Display Rate frames or Tick Resolution.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Keys", meta = (DisplayName = "Transform (Constraint Key)"))
	void Transform(FFrameNumber OffsetFrame, double Scale, FFrameNumber PivotFrame, FSequencerScriptingRange ScriptingRange, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate)
	{
		if (!CheckScriptingAccess(true))
		{
			return;
		}
		Impl::TransformKeysInChannel(ChannelHandle, OwningSequence, OwningSection, OffsetFrame, Scale, PivotFrame, ScriptingRange, TimeUnit);
	}

	/**
	* @return The constraint whose active state this channel animates.
	* Raises a script error and returns null if the owning sequence or section is missing or inaccessible, or the constraint is not found.
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Constraints", meta = (DisplayName = "Get Constraint (Constraint Channel)"))
	UTickableConstraint* GetConstraint()
	{
		if (!CheckScriptingAccess(false))
		{
			return nullptr;
		}
		IMovieSceneConstrainedSection* Section = Cast<IMovieSceneConstrainedSection>(OwningSection.Get());
		FMovieSceneConstraintChannel* Channel = ChannelHandle.Get();
		UTickableConstraint* Constraint = (Section && Channel) ? Section->FindConstraint(Channel) : nullptr;
		if (!Constraint)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("GetConstraint: No constraint is associated with this channel"));
		}
		return Constraint;
	}
public:
	TWeakObjectPtr<UMovieSceneSequence> OwningSequence;
	TWeakObjectPtr<UMovieSceneSection> OwningSection;
	TMovieSceneChannelHandle<FMovieSceneConstraintChannel> ChannelHandle;
};
