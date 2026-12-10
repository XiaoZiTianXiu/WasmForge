// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/List.h"
#include "CoreTypes.h"
#include "EventHandlers/MovieSceneDataEventContainer.h"

class UMovieSceneSignedObject;

namespace UE
{
namespace MovieScene
{

class ISignedObjectEventHandler
{
public:

	virtual void OnModifiedIndirectly(UMovieSceneSignedObject*) {}
	virtual void OnModifiedDirectly(UMovieSceneSignedObject*) {}

#if WITH_EDITOR
	virtual void OnPostUndo() {}
#endif
};



} // namespace MovieScene
} // namespace UE

