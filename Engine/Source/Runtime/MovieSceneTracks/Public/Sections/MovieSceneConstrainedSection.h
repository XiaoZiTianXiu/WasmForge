// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/NameTypes.h"
#include "UObject/Interface.h"
#include "MovieSceneSection.h"
#include "ConstraintsManager.h"
#include "ConstraintChannel.h"
#include "MovieSceneConstrainedSection.generated.h"

struct FGuid;
struct FMovieSceneChannel;

/**
 * Functionality to add to sections that contain constraints
 */

UINTERFACE(MinimalAPI)
class UMovieSceneConstrainedSection : public UInterface
{
public:
	GENERATED_BODY()
};

/**
 * Interface to be added to UMovieSceneSection types when they contain entity data
 */
class IMovieSceneConstrainedSection
{
public:

	GENERATED_BODY()
	MOVIESCENETRACKS_API IMovieSceneConstrainedSection();

	DECLARE_MULTICAST_DELEGATE_TwoParams(FConstraintChannelAddedEvent, IMovieSceneConstrainedSection*, FMovieSceneConstraintChannel*);


	/*
	* If it has that constraint with that Name
	*/
	virtual bool HasConstraintChannel(const FGuid& InGuid) const = 0;

	/*
	* Get constraint with that name
	*/
	virtual FConstraintAndActiveChannel* GetConstraintChannel(const FGuid& InConstraintGuid) = 0;

	/*
	*  Add Constraint channel
	*/
	virtual void AddConstraintChannel(UTickableConstraint* InConstraint) = 0;
	
	/*
	*  Remove Constraint channel
	*/
	virtual void RemoveConstraintChannel(const UTickableConstraint* InConstraint) = 0;

	/*
	*  Get a reference to the channels
	*/
	virtual TArray<FConstraintAndActiveChannel>& GetConstraintsChannels() = 0;

	/*
	*  Get a const reference to the channels
	*/
	virtual const TArray<FConstraintAndActiveChannel>& GetConstraintsChannels() const = 0;

	/*
	*  Replace the constraint with the specified name with the new one
	*/
	virtual void ReplaceConstraint(const FName InConstraintName, UTickableConstraint* InConstraint) = 0;

	/*
	* Added Delegate
	*/
	 FConstraintChannelAddedEvent& ConstraintChannelAdded() { return OnConstraintChannelAdded; }

	 /*
	 *  What to do if the constraint object has been changed, for example by an undo or redo. By default nothing to be overriden if needed.
	 */
	 virtual void OnConstraintsChanged() {};

	/*
	*  SetToNotRemoveChannel when we are told a constraint is removed, we need this sometimes sincet his will be destructive
	*/
	 MOVIESCENETRACKS_API void SetDoNoRemoveChannel(bool bInDoNotRemoveChannel);

	/*
	*  Removed delegate that get's added by the track editor
	*/
	FDelegateHandle OnConstraintRemovedHandle;

	/*
	* Find the constraint named ConstraintName
	*/
	MOVIESCENETRACKS_API UTickableConstraint* FindConstraint(const FName InConstraintName) const;

	/*
	* Find the constraint from the channel
	*/
	MOVIESCENETRACKS_API UTickableConstraint* FindConstraint(FMovieSceneChannel* InChannel) const;

	/*
	* Removes the constraint named ConstraintName
	*/
	MOVIESCENETRACKS_API bool RemoveConstraint(UWorld* InWorld, const FName InConstraintName, const bool bDoNotCompensate) const;
	
	/*
    * Removes all the constraints stored in this section
    */
	MOVIESCENETRACKS_API bool RemoveAllConstraints(UWorld* InWorld, const bool bDoNotCompensate) const;

protected:

	FConstraintChannelAddedEvent OnConstraintChannelAdded;
	bool bDoNotRemoveChannel = false;

};

/**
 * Stateless helpers for reasoning about constraint switch-boundary structure on constrained sections.
 */
struct FMovieSceneConstrainedSectionHelper
{
	/**
	 * Whether a key on InChannel at InTime is a constraint switch-boundary companion (one tick before a constraint
	 * activation boundary, on a compensated child transform channel). False for any non-matching or non-constrained section.
	 */
	static MOVIESCENETRACKS_API bool IsConstraintBoundaryCompanionKey(const UMovieSceneSection& InSection, const FMovieSceneChannel* InChannel, FFrameNumber InTime);

	/**
	 * Whether InChannel is one of this section's constraint active-state (switch) channels - the curve whose keys
	 * flip which constraint is active (the switch curve itself, not a companion transform channel). False for any
	 * non-matching or non-constrained section.
	 */
	static MOVIESCENETRACKS_API bool IsConstraintSwitchChannel(const UMovieSceneSection& InSection, const FMovieSceneChannel* InChannel);
};
