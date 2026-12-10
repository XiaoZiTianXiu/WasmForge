// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Object.h"
#include "MovieSceneVisibilitySectionRecorderSettings.generated.h"

UCLASS()
class UMovieSceneVisibilitySectionRecorderSettings : public UObject
{
public:
	GENERATED_BODY()

	UMovieSceneVisibilitySectionRecorderSettings()
		: bRecordVisibility(true)
	{}

	/** Whether to record actor visibility. */
	UPROPERTY(EditAnywhere, Category = "Actor Recording")
	bool bRecordVisibility;
};

