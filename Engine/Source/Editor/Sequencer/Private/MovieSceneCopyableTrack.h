// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "MovieSceneCopyableTrack.generated.h"

class UMovieSceneTrack;

UCLASS(Transient)
class UMovieSceneCopyableTrack : public UObject
{
public:
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UMovieSceneTrack> Track;

	UPROPERTY()
	bool bIsRootTrack;

	UPROPERTY()
	bool bIsCameraCutTrack;

	UPROPERTY()
	TArray<FName> FolderPath;
};
