// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/ObjectPtr.h"
#include "MovieSceneSection.h"

#include "MovieSceneConstraintChannelHelper.generated.h"

#define UE_API MOVIESCENETOOLS_API

class IMovieSceneConstrainedSection;
struct ITransformConstraintChannelInterface;
class UWorld;
class UTickableConstraint;
class ISequencer;
class UMovieSceneSection;
class UTickableTransformConstraint;
class UTickableParentConstraint;
class UTransformableHandle;
struct FMovieSceneConstraintChannel;
struct FFrameNumber;
struct FConstraintAndActiveChannel;
enum class EMovieSceneKeyInterpolation : uint8;

UENUM()
enum class ECreationTime : uint8
{
	CurrentFrame,
	FromStart,
	Infinite,
	// FromRange
};

USTRUCT()
struct FSequencerCreationOptions
{
	GENERATED_BODY()

	/** Whether to create the constraint at the current frame, at the beginning of the sequence, or infinitely. */
	UPROPERTY(EditAnywhere, Category=Options)
	ECreationTime CreationTime = ECreationTime::CurrentFrame;
};

struct FCompensationEvaluator
{
public:
	TArray<FTransform> ChildLocals;
	TArray<FTransform> ChildGlobals;
	TArray<FTransform> SpaceGlobals;
	// Per-frame OLD parent-to-world (child's parent space before the switch), populated by
	// ComputeLocalTransforms and ComputeLocalTransformsForBaking; used to route tangents old->world->new parent.
	TArray<FTransform> OldParentGlobals;

	UE_API FCompensationEvaluator(UTickableTransformConstraint* InConstraint);

	struct FEvalParameters
	{
		FEvalParameters(const TSharedPtr<ISequencer>& InSequencer, const TArray<FFrameNumber>& InFrames)
			: Sequencer(InSequencer.Get())
			, Frames(InFrames)
		{}

		bool IsValid() const
		{
			return Sequencer && !Frames.IsEmpty();
		}
		
		ISequencer* Sequencer = nullptr;
		const TConstArrayView<const FFrameNumber> Frames;
		bool bToActive = false;
		bool bKeepCurrent = false;
		bool bInfiniteAtLeft = false;
		TOptional<FFrameNumber> OptCurrentFrame;
		bool bPropagateRelative = true;
	};
	
	UE_API void ComputeLocalTransforms(UWorld* InWorld, const FEvalParameters& InEvalParams);
	UE_API void ComputeLocalTransformsBeforeDeletion(UWorld* InWorld, const FEvalParameters& InEvalParams);
	UE_API void ComputeCompensation(UWorld* InWorld, const TSharedPtr<ISequencer>& InSequencer, const FFrameNumber& InTime);
	// Preserves the world pose sampled at InGlobalTime by re-expressing it into the space active at InLocalTime,
	// sampling the space on the InLocalTime (write) side so a key compensated across a switch boundary lands correctly.
	UE_API void ComputeCompensation(UWorld* InWorld, const TSharedPtr<ISequencer>& InSequencer, const FFrameNumber& InGlobalTime, const FFrameNumber& InLocalTime);
	// Like ComputeCompensation, but the world pose to preserve is SUPPLIED (InWorldToPreserve) rather than sampled from
	// the sequence. Evaluates the constraint state fresh at InFrame and expresses InWorldToPreserve into the space active
	// there (constraint-aware: it folds in the constraint's offset, which the raw ComputeLocalTransforms path does not).
	// Result is left in ChildLocals[0]. Used to preserve an existing key's world when a switch key sweeps it into the
	// constraint space - the world must be captured before the switch commits, then re-expressed here afterwards.
	UE_API void ComputeLocalToKeepWorld(UWorld* InWorld, const TSharedPtr<ISequencer>& InSequencer, const FFrameNumber& InFrame, const FTransform& InWorldToPreserve);
	UE_API void ComputeLocalTransformsForBaking(UWorld* InWorld, const FEvalParameters& InEvalParams);
	UE_API void CacheTransforms(UWorld* InWorld, const FEvalParameters& InEvalParams);
	UE_API void ComputeCurrentTransforms(UWorld* InWorld);
	
private:

	UE_API const TArray< TWeakObjectPtr<UTickableConstraint> > GetHandleTransformConstraints(UWorld* InWorld) const;

	UTickableTransformConstraint* Constraint = nullptr;
	UTransformableHandle* Handle = nullptr;
};

struct FConstraintSections
{
	UMovieSceneSection* ConstraintSection = nullptr;
	UMovieSceneSection* ChildTransformSection = nullptr;
	UMovieSceneSection* ParentTransformSection = nullptr;
	FConstraintAndActiveChannel* ActiveChannel = nullptr;
	ITransformConstraintChannelInterface* Interface = nullptr;
};
struct FMovieSceneConstraintChannelHelper
{
public:

	static UE_API bool AddConstraintToSequencer(
		const TSharedPtr<ISequencer>& InSequencer,
		UTickableTransformConstraint* InConstraint,
		const FSequencerCreationOptions& InOptions = FSequencerCreationOptions());
	
	/** Adds an active key if needed and does the compensation when switching. Will use the optional active and time if set. 
	Will return true if key is actually set, may not be if the value is the same.*/
	static UE_API bool SmartConstraintKey(
		const TSharedPtr<ISequencer>& InSequencer,
		UTickableTransformConstraint* InConstraint, 
		const TOptional<bool>& InOptActive,
		const TOptional<FFrameNumber>& InOptFrameTime);
	
	/** Compensate transform on handles when a constraint switches state. */
	static UE_API void Compensate(
		const TSharedPtr<ISequencer>& InSequencer,
		const UTickableTransformConstraint* InConstraint,
		const TOptional<FFrameNumber>& InOptTime,
		const bool bCompPreviousTick);
	
	static UE_API void CompensateIfNeeded(
		const TSharedPtr<ISequencer>& InSequencer,
		IMovieSceneConstrainedSection* Section,
		const TOptional<FFrameNumber>& OptionalTime,
		const bool bCompPreviousTick,
		const int32 InChildHash = INDEX_NONE);
		
	static UE_API void HandleConstraintRemoved(
		UTickableConstraint* InConstraint,
		const FMovieSceneConstraintChannel* InChannel,
		const TSharedPtr<ISequencer>& InSequencer,
		UMovieSceneSection* InSection);

	static UE_API void HandleConstraintKeyDeleted(
		UTickableTransformConstraint* InConstraint,
		const FMovieSceneConstraintChannel* InConstraintChannel,
		const TSharedPtr<ISequencer>& InSequencer,
		UMovieSceneSection* InSection,
		const FFrameNumber& InTime);

	static UE_API void HandleConstraintKeyMoved(
		const UTickableTransformConstraint* InConstraint,
		const FMovieSceneConstraintChannel* InConstraintChannel,
		UMovieSceneSection* InSection,
		const FFrameNumber& InCurrentFrame, const FFrameNumber& InNextFrame);

	/* Get the section and the channel for the given constraint, will be nullptr's if it doesn't exist in Sequencer*/
	static UE_API FConstraintSections  GetConstraintSectionAndChannel(
		const UTickableTransformConstraint* InConstraint,
		const TSharedPtr<ISequencer>& InSequencer);

	/* For the given constraint get all of the transform keys for it's child and parent handles*/
	static UE_API void GetTransformFramesForConstraintHandles(
		const UTickableTransformConstraint* InConstraint,
		const TSharedPtr<ISequencer>& InSequencer,
		const FFrameNumber& StartFrame,
		const FFrameNumber& EndFrame,
		TArray<FFrameNumber>& OutFramesToBake);


	/**
	 * Gathers the frames needing transform compensation when the constraint's active state is set to InActiveValueToBeSet.
	 * If InTime is unset, every keyed frame on InChannels is returned. Otherwise the result leads with InTime, followed by
	 * the later keyed frames up to the first one already evaluating to InActiveValueToBeSet, with two exceptions: an
	 * infinite channel takes every later keyed frame regardless of state, and keying at or before the first (inactive) key
	 * of a channel that defaults to active takes the frames preceding InTime instead, to compensate its left hand side.
	 */
	template<typename ChannelType>
	static void GetFramesToCompensate(
		const FMovieSceneConstraintChannel& InActiveChannel,
		const bool InActiveValueToBeSet,
		const TOptional<FFrameNumber>& InTime,
		const TArrayView<ChannelType*>& InChannels,
		TArray<FFrameNumber>& OutFrames);

	/**
	 * Gathers the frames needing transform compensation for the active key at InTime: InTime itself plus the later keyed
	 * frames on InChannels, stopping at the next active key that flips the state or taking all of them if it never flips.
	 * Does nothing unless InActiveChannel has a key exactly at InTime.
	 */
	template< typename ChannelType >
	static void GetFramesAfter(
		const FMovieSceneConstraintChannel& InActiveChannel,
		const FFrameNumber& InTime,
		const TArrayView<ChannelType*>& InChannels,
		TArray<FFrameNumber>& OutFrames);

	/**
	 * Gathers every key time of InActiveChannel, whatever its value, plus the keyed frames on InChannels that evaluate as
	 * active. An infinite channel ignores its own keys and returns every keyed frame on InChannels; a non-infinite channel
	 * with no keys yields nothing.
	 */
	template< typename ChannelType >
	static void GetFramesWithinActiveState(
		const FMovieSceneConstraintChannel& InActiveChannel,
		const TArrayView<ChannelType*>& InChannels,
		TArray<FFrameNumber>& OutFrames);

	/**
	 * Shifts the transform keys sitting on InCurrentTime to InNextTime, so they follow an active key that has moved.
	 * Keys match within one tick rather than one frame, so in practice only keys authored at InCurrentTime are moved.
	 */
	template< typename ChannelType >
	static void MoveTransformKeys(
		const TArrayView<ChannelType*>& InChannels,
		const FFrameNumber& InCurrentTime,
		const FFrameNumber& InNextTime);

	/** delete transform keys at that time */
	template< typename ChannelType >
	static void DeleteTransformKeys(
		const TArrayView<ChannelType*>& InChannels,
		const FFrameNumber& InTime);

	/** Change key interpolation at the specified time*/
	template< typename ChannelType >
	static void ChangeKeyInterpolation(
		const TArrayView<ChannelType*>& InChannels,
		const FFrameNumber& InTime,
		EMovieSceneKeyInterpolation KeyInterpolation);

	static UE_API void HandleConstraintPropertyChanged(
		UTickableTransformConstraint* InConstraint,
		const FMovieSceneConstraintChannel& InActiveChannel,
		const FPropertyChangedEvent& InPropertyChangedEvent,
		const TSharedPtr<ISequencer>& InSequencer,
		UMovieSceneSection* InSection);

	template< typename ChannelType >
	static TArray<FFrameNumber> GetTransformTimes(
		const TArrayView<ChannelType*>& InChannels,
		const FFrameNumber& StartTime, 
		const FFrameNumber& EndTime);

	template< typename ChannelType >
	static  void DeleteTransformTimes(
		const TArrayView<ChannelType*>& InChannels,
		const FFrameNumber& StartTime,
		const FFrameNumber& EndTime,
		EMovieSceneTransformChannel Channels = EMovieSceneTransformChannel::AllTransform);

	/** this will only set the value son channels with keys at the specified time, reusing tangent time etc. */
	template< typename ChannelType >
	static void SetTransformTimes(
		const TArrayView<ChannelType*>& InChannels,
		const TArray<FFrameNumber>& Frames,
		const TArray<FTransform>& Transforms);

	/** Checks whether the key to be added is prior to the current frame and updates the frames to be compensated accordingly. */
	template<typename ChannelType>
	static TPair<TOptional<FFrameNumber>, bool> IsActiveKeyAddedBeforeCurrentTime(
		const FFrameNumber& InCurrentTime,
		const FFrameNumber& InTime,
		const TArrayView<ChannelType*>& InChannels,
		TArray<FFrameNumber>& InOutFramesToCompensate);
	
	static UE_API bool bDoNotCompensate;

private:
	/** Get the animatable interface for that handle if registered. */
	static UE_API ITransformConstraintChannelInterface* GetHandleInterface(const UTransformableHandle* InHandle);
	
	/** For the given handle create any movie scene binding for it based upon the current sequencer that's open*/
	static UE_API void CreateBindingIDForHandle(const TSharedPtr<ISequencer>& InSequencer, UTransformableHandle* InHandle);

	/** For the given handle, return true if a binding exists and if that binding represents a spawnable. */
	static UE_API bool IsHandleSpawnable(const TSharedPtr<ISequencer>& InSequencer, const UTransformableHandle* InHandle);

	/** Compensate scale keys when enabling/disabling scaling for parent constraints. */
	static UE_API void CompensateScale(
		UTickableParentConstraint* InParentConstraint,
		const FMovieSceneConstraintChannel& InActiveChannel,
		const TSharedPtr<ISequencer>& InSequencer,
		UMovieSceneSection* InSection);

	/** Handle offset modifications so that the child's transform channels are synced. */
	static UE_API void HandleOffsetChanged(
		UTickableTransformConstraint* InConstraint,
		const FMovieSceneConstraintChannel& InActiveChannel,
		const TSharedPtr<ISequencer>& InSequencer);
};

#undef UE_API
