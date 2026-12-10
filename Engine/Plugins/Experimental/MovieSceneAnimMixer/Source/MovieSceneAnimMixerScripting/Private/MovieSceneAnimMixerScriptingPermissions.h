// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "MovieSceneAnimMixerScriptingErrors.h"

class UMovieSceneAnimationMixerLayer;
class UMovieSceneAnimationMixerTrack;
class UClass;
class UObject;

/**
 * Access gates for AnimMixer scripting. The Is* variants report a failure through OutError and never
 * raise, so asynchronous entry points can fail their result instead. The Check* variants raise a script
 * error with the same message and return false; callers must return immediately on false.
 */
namespace UE::MovieSceneAnimMixerScripting::Private
{
	bool IsTrackAccessible(const UMovieSceneAnimationMixerTrack* Track, bool bRequireWritable, FString& OutError);
	bool IsLayerAccessible(const UMovieSceneAnimationMixerLayer* Layer, bool bRequireWritable, FString& OutError);
	bool IsDecorationObjectAccessible(const UObject* Object, bool bRequireWritable, FString& OutError);

	/** True when the class is live and its owning asset, if any, is visible and allowed in this editor. Applies to decoration and transition classes alike. */
	bool IsClassVisible(const UClass* Class);

	bool CheckTrackAccess(const UMovieSceneAnimationMixerTrack* Track, bool bRequireWritable);
	bool CheckLayerAccess(const UMovieSceneAnimationMixerLayer* Layer, bool bRequireWritable);
	bool CheckDecorationObjectAccess(const UObject* Object, bool bRequireWritable);
	bool CheckDecorationClassAccess(const UClass* DecorationClass);
}
