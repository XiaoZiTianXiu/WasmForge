// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/List.h"
#include "CoreTypes.h"
#include "EventHandlers/MovieSceneDataEventContainer.h"

class UMovieScene;
class UMovieSceneFolder;
class UMovieSceneTrack;
class UMovieSceneClock;
struct FGuid;
struct FMovieSceneBinding;
struct FMovieSceneMarkedFrame;

enum class EUpdateClockSource : uint8;

namespace UE
{
namespace MovieScene
{

class ISequenceDataEventHandler
{
public:

	virtual void OnTrackAdded(UMovieSceneTrack*)           {}

	virtual void OnTrackRemoved(UMovieSceneTrack*)         {}

	virtual void OnBindingAdded(const FMovieSceneBinding&) {}

	virtual void OnBindingRemoved(const FGuid&)            {}

	virtual void OnRootFolderAdded(UMovieSceneFolder*)     {}

	virtual void OnRootFolderRemoved(UMovieSceneFolder*)   {}

	virtual void OnTrackAddedToBinding(UMovieSceneTrack* Track, const FGuid& ObjectBindingID) {}

	virtual void OnTrackRemovedFromBinding(UMovieSceneTrack* Track, const FGuid& ObjectBindingID) {}

	virtual void OnBindingParentChanged(const FGuid& ObjectBindingID, const FGuid& NewParent) {}

	virtual void OnClockChanged(EUpdateClockSource NewClock, UMovieSceneClock* NewCustomClock) {}

	/** Called after AddMarkedFrame inserts a marked frame, with the mark's post-sort index */
	virtual void OnMarkedFrameAdded(const FMovieSceneMarkedFrame& AddedMarkedFrame, const int32 InMarkIndex) {}

	/** Called after DeleteMarkedFrame or DeleteMarkedFrames removes a marked frame, once per removed
	 * mark. Receives the removed mark's value and the index it was removed from. */
	virtual void OnMarkedFrameRemoved(const FMovieSceneMarkedFrame& RemovedMarkedFrame, const int32 InMarkIndex) {}

	/** Called after SetMarkedFrame rewrites an existing marked frame. Receives the mark's old and new
	 * values, and the written mark's index at the time of the write. */
	virtual void OnMarkedFrameChanged(const FMovieSceneMarkedFrame& PreEditMarkedFrame, const FMovieSceneMarkedFrame& PostEditMarkedFrame, const int32 InMarkIndex) {}

	/** Called after sorting reorders the marked frames array. Index-keyed observers must re-resolve
	 * their indices. Not called when a sort leaves the order unchanged. */
	virtual void OnMarkedFramesSorted() {}

	virtual void OnDecorationAdded(UObject* AddedDecoration) {}

	virtual void OnDecorationRemoved(UObject* RemovedDecoration) {}

};

} // namespace MovieScene
} // namespace UE

