// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/List.h"
#include "CoreTypes.h"
#include "EventHandlers/MovieSceneDataEventContainer.h"

class UMovieSceneSection;

namespace UE
{
namespace MovieScene
{

class ISectionEventHandler
{
public:

	virtual void OnRowChanged(UMovieSceneSection*) {}

	virtual void OnDecorationAdded(UObject* AddedDecoration) {}

	virtual void OnDecorationRemoved(UObject* RemovedDecoration) {}
};

} // namespace MovieScene
} // namespace UE

