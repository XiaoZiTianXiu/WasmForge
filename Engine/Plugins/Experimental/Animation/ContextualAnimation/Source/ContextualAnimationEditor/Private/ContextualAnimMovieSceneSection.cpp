// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ContextualAnimMovieSceneSection.h"
#include "ContextualAnimMovieSceneTrack.h"
#include "ContextualAnimViewModel.h"
#include "ContextualAnimSceneAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ContextualAnimMovieSceneSection)

UContextualAnimMovieSceneTrack& UContextualAnimMovieSceneSection::GetOwnerTrack() const
{
	UContextualAnimMovieSceneTrack* OwnerTrackPtr = GetTypedOuter<UContextualAnimMovieSceneTrack>();
	check(OwnerTrackPtr);

	return *OwnerTrackPtr;
}

void UContextualAnimMovieSceneSection::Initialize(int32 InSectionIdx, int32 InAnimSetIdx, int32 InAnimTrackIdx, int32 InSegmentIdx)
{
	SectionIdx = InSectionIdx;
	AnimSetIdx = InAnimSetIdx;
	AnimTrackIdx = InAnimTrackIdx;
	SegmentIdx = InSegmentIdx;
}

FContextualAnimTrack& UContextualAnimMovieSceneSection::GetAnimTrack() const
{
	const FContextualAnimTrack* AnimTrack = GetOwnerTrack().GetViewModel().GetSceneAsset()->GetAnimTrack(SectionIdx, AnimSetIdx, AnimTrackIdx);
	check(AnimTrack);

	return *const_cast<FContextualAnimTrack*>(AnimTrack);
}
