// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerScriptingPermissions.h"

#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "SequencerScriptingAccess.h"
#include "UObject/Class.h"
#include "UObject/UObjectBaseUtility.h"

namespace UE::MovieSceneAnimMixerScripting::Private
{
	bool IsTrackAccessible(const UMovieSceneAnimationMixerTrack* Track, bool bRequireWritable, FString& OutError)
	{
		if (!Track)
		{
			OutError = TEXT("Cannot access a null animation mixer track");
			return false;
		}
		if (!IsValid(Track))
		{
			OutError = TEXT("Invalid animation mixer track");
			return false;
		}
		return UE::SequencerScripting::IsObjectAccessibleForScripting(Track, bRequireWritable, OutError);
	}

	bool IsLayerAccessible(const UMovieSceneAnimationMixerLayer* Layer, bool bRequireWritable, FString& OutError)
	{
		if (!Layer)
		{
			OutError = TEXT("Cannot access a null animation mixer layer");
			return false;
		}
		if (!IsValid(Layer))
		{
			OutError = TEXT("Invalid animation mixer layer");
			return false;
		}
		const UMovieSceneAnimationMixerTrack* Track = Layer->GetMixerTrack();
		if (!IsTrackAccessible(Track, bRequireWritable, OutError))
		{
			return false;
		}
		if (Track->GetLayers().IndexOfByKey(Layer) == INDEX_NONE)
		{
			OutError = TEXT("The layer is not in its owning animation mixer track");
			return false;
		}
		return true;
	}

	bool IsDecorationObjectAccessible(const UObject* Object, bool bRequireWritable, FString& OutError)
	{
		if (!Object)
		{
			OutError = TEXT("Cannot access a null decoration object");
			return false;
		}
		if (!IsValid(Object))
		{
			OutError = TEXT("Invalid decoration object");
			return false;
		}
		if (!IsClassVisible(Object->GetClass()))
		{
			OutError = TEXT("The decoration object's class is not visible in this editor");
			return false;
		}

		// A layer or mixer track in the outer chain must also pass its own membership checks.
		const UMovieSceneAnimationMixerLayer* Layer = Cast<UMovieSceneAnimationMixerLayer>(Object);
		if (!Layer)
		{
			Layer = Object->GetTypedOuter<UMovieSceneAnimationMixerLayer>();
		}
		if (Layer)
		{
			if (!IsLayerAccessible(Layer, bRequireWritable, OutError))
			{
				return false;
			}
		}
		else
		{
			const UMovieSceneAnimationMixerTrack* Track = Cast<UMovieSceneAnimationMixerTrack>(Object);
			if (!Track)
			{
				Track = Object->GetTypedOuter<UMovieSceneAnimationMixerTrack>();
			}
			if (Track && !IsTrackAccessible(Track, bRequireWritable, OutError))
			{
				return false;
			}
		}

		// Covers the object's own section and movie scene, which a layer or track check above does not.
		return UE::SequencerScripting::IsObjectAccessibleForScripting(Object, bRequireWritable, OutError);
	}

	bool IsClassVisible(const UClass* Class)
	{
		if (!IsValid(Class))
		{
			return false;
		}
		FString Error;
		return UE::SequencerScripting::IsAssetAccessibleForScripting(Class, false, Error);
	}

	bool CheckTrackAccess(const UMovieSceneAnimationMixerTrack* Track, bool bRequireWritable)
	{
		FString Error;
		if (!IsTrackAccessible(Track, bRequireWritable, Error))
		{
			RaiseScriptError(Error);
			return false;
		}
		return true;
	}

	bool CheckLayerAccess(const UMovieSceneAnimationMixerLayer* Layer, bool bRequireWritable)
	{
		FString Error;
		if (!IsLayerAccessible(Layer, bRequireWritable, Error))
		{
			RaiseScriptError(Error);
			return false;
		}
		return true;
	}

	bool CheckDecorationObjectAccess(const UObject* Object, bool bRequireWritable)
	{
		FString Error;
		if (!IsDecorationObjectAccessible(Object, bRequireWritable, Error))
		{
			RaiseScriptError(Error);
			return false;
		}
		return true;
	}

	bool CheckDecorationClassAccess(const UClass* DecorationClass)
	{
		if (!IsValid(DecorationClass))
		{
			RaiseScriptError(TEXT("Invalid decoration class"));
			return false;
		}
		if (!IsClassVisible(DecorationClass))
		{
			RaiseScriptError(TEXT("The decoration class is not visible in this editor"));
			return false;
		}
		return true;
	}
}
