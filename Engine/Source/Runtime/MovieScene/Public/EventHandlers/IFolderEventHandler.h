// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/List.h"
#include "CoreTypes.h"
#include "EventHandlers/MovieSceneDataEventContainer.h"

class UMovieSceneFolder;
class UMovieSceneTrack;
struct FGuid;
struct FMovieSceneBinding;

namespace UE
{
namespace MovieScene
{

class IFolderEventHandler
{
public:

	virtual void OnTrackAdded(UMovieSceneTrack* Track) {}
	virtual void OnTrackRemoved(UMovieSceneTrack* Track) {}

	virtual void OnObjectBindingAdded(const FGuid& ObjectBinding) {}
	virtual void OnObjectBindingRemoved(const FGuid& ObjectBinding) {}

	virtual void OnChildFolderAdded(UMovieSceneFolder* Folder) {}
	virtual void OnChildFolderRemoved(UMovieSceneFolder* Folder) {}

	virtual void OnPostUndo() {}
};

} // namespace MovieScene
} // namespace UE

