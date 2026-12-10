// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneHitProxy.h"
#include "GenericPlatform/ICursor.h"

IMPLEMENT_HIT_PROXY(HMovieSceneKeyProxy, HHitProxy);

HMovieSceneKeyProxy::HMovieSceneKeyProxy(class UMovieSceneTrack* InTrack, const FTrajectoryKey& InKey)
	: HHitProxy(HPP_UI)
	, MovieSceneTrack(InTrack)
	, Key(InKey)
{}

EMouseCursor::Type HMovieSceneKeyProxy::GetMouseCursor()
{
	return EMouseCursor::Crosshairs;
}
