// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"
#include "Features/IModularFeature.h"

#define UE_API SERIALIZEDRECORDERINTERFACE_API


class UMovieSceneSequence;
class UWorld;

class  ISerializedRecorder : public IModularFeature
{
public:
	virtual ~ISerializedRecorder() = default;

	static UE_API FName ModularFeatureName;
	virtual bool LoadRecordedSequencerFile(UMovieSceneSequence* InMovieSceneSequence, UWorld *PlaybackContext, const FString& InFileName, TFunction<void()> InCompletionCallback) = 0;
};

#undef UE_API
