// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISequencer.h"

#define UE_API MOVIESCENETOOLS_API

class FLevelSequenceFBXInterop
{
public:

	UE_API FLevelSequenceFBXInterop(TSharedRef<ISequencer> InSequencer);

	/** Imports the animation from an fbx file. */
	UE_API void ImportFBX();
	UE_API void ImportFBXOntoSelectedNodes();

	/** Exports the animation to an fbx file. */
	UE_API void ExportFBX();

private:

	/** Exports sequence to a FBX file */
	UE_API void ExportFBXInternal(const FString& ExportFilename, const TArray<FGuid>& Bindings, const TArray<UMovieSceneTrack*>& Tracks);

private:

	TWeakPtr<ISequencer> WeakSequencer;
};

#undef UE_API
