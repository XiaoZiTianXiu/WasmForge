// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sections/MovieSceneConstrainedSection.h"

#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Transform/TransformableHandle.h"
#include "Transform/TransformConstraint.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneConstrainedSection)


IMovieSceneConstrainedSection::IMovieSceneConstrainedSection() : bDoNotRemoveChannel(false)
{
}


void IMovieSceneConstrainedSection::SetDoNoRemoveChannel(bool bInDoNotRemoveChannel)
{
	bDoNotRemoveChannel = bInDoNotRemoveChannel;
}

UTickableConstraint* IMovieSceneConstrainedSection::FindConstraint(const FName InConstraintName) const
{
	const TArray<FConstraintAndActiveChannel>& Constraints = GetConstraintsChannels();
	const int32 ConstraintIndex = Constraints.IndexOfByPredicate([InConstraintName](const FConstraintAndActiveChannel& ConstraintChannel)
		{
			UTickableConstraint* Constraint = ConstraintChannel.GetConstraint().Get();
			return Constraint && Constraint->GetFName() == InConstraintName;
		});
	return ConstraintIndex != INDEX_NONE ? Constraints[ConstraintIndex].GetConstraint() : nullptr;
}

UTickableConstraint* IMovieSceneConstrainedSection::FindConstraint(FMovieSceneChannel* InChannel) const
{
	const TArray<FConstraintAndActiveChannel>& Constraints = GetConstraintsChannels();
	const int32 ConstraintIndex = Constraints.IndexOfByPredicate([InChannel](const FConstraintAndActiveChannel& ConstraintChannel)
		{
			return (InChannel && &ConstraintChannel.ActiveChannel == InChannel);

		});
	return ConstraintIndex != INDEX_NONE ? Constraints[ConstraintIndex].GetConstraint() : nullptr;
}


bool IMovieSceneConstrainedSection::RemoveConstraint(UWorld* InWorld, const FName InConstraintName, const bool bDoNotCompensate) const
{
	UTickableConstraint* Constraint = FindConstraint(InConstraintName);
	if (InWorld && Constraint)
	{
		return FConstraintsManagerController::Get(InWorld).RemoveConstraint(Constraint, bDoNotCompensate);
	}
	return false;
}

bool IMovieSceneConstrainedSection::RemoveAllConstraints(UWorld* InWorld, const bool bDoNotCompensate) const
{
	bool bRemoved = false;

	if (InWorld)
	{
		const TArray<FConstraintAndActiveChannel> ConstraintAndActiveChannels = GetConstraintsChannels();
		for (const FConstraintAndActiveChannel& ActiveChannel : ConstraintAndActiveChannels)
		{
			if (FConstraintsManagerController::Get(InWorld).RemoveConstraint(ActiveChannel.GetConstraint(), bDoNotCompensate))
			{
				bRemoved = true;
			}
		}
	}

	return bRemoved;
}

bool FMovieSceneConstrainedSectionHelper::IsConstraintBoundaryCompanionKey(const UMovieSceneSection& InSection, const FMovieSceneChannel* InChannel, FFrameNumber InTime)
{
	if (!InChannel)
	{
		return false;
	}

	const IMovieSceneConstrainedSection* ConstrainedSection = Cast<IMovieSceneConstrainedSection>(&InSection);
	if (!ConstrainedSection)
	{
		return false;
	}

	for (const FConstraintAndActiveChannel& ConstraintChannel : ConstrainedSection->GetConstraintsChannels())
	{
		const UTickableTransformConstraint* Constraint = Cast<UTickableTransformConstraint>(ConstraintChannel.GetConstraint().Get());
		if (!Constraint || !Constraint->ChildTRSHandle)
		{
			continue;
		}

		// A companion sits one tick before a boundary T where the active state flips: InTime is a T-1 iff the
		// active state there differs from the state one tick later.
		bool bActiveAtTime = false;
		bool bActiveAfter = false;
		ConstraintChannel.ActiveChannel.Evaluate(InTime, bActiveAtTime);
		ConstraintChannel.ActiveChannel.Evaluate(InTime + 1, bActiveAfter);
		if (bActiveAtTime == bActiveAfter)
		{
			continue;
		}

		// Only the constraint's compensated child transform channels carry a companion; other channels keyed at
		// this tick (if any) are unrelated and must still snap.
		const UTransformableHandle* ChildHandle = Constraint->ChildTRSHandle;
		for (const FMovieSceneFloatChannel* FloatChannel : ChildHandle->GetFloatChannels(&InSection))
		{
			if (FloatChannel == InChannel)
			{
				return true;
			}
		}
		for (const FMovieSceneDoubleChannel* DoubleChannel : ChildHandle->GetDoubleChannels(&InSection))
		{
			if (DoubleChannel == InChannel)
			{
				return true;
			}
		}
	}

	return false;
}

bool FMovieSceneConstrainedSectionHelper::IsConstraintSwitchChannel(const UMovieSceneSection& InSection, const FMovieSceneChannel* InChannel)
{
	if (!InChannel)
	{
		return false;
	}

	const IMovieSceneConstrainedSection* ConstrainedSection = Cast<IMovieSceneConstrainedSection>(&InSection);
	if (!ConstrainedSection)
	{
		return false;
	}

	for (const FConstraintAndActiveChannel& ConstraintChannel : ConstrainedSection->GetConstraintsChannels())
	{
		// The active-state curve is a FMovieSceneChannel base subobject of ConstraintChannel; comparing the live
		// raw pointer against &ActiveChannel identifies the switch curve without caching anything across a proxy rebuild.
		if (static_cast<const FMovieSceneChannel*>(&ConstraintChannel.ActiveChannel) == InChannel)
		{
			return true;
		}
	}

	return false;
}
