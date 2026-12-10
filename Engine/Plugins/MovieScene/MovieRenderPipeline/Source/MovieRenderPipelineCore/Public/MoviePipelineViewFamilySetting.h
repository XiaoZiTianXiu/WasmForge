// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MoviePipelineSetting.h"
#include "MoviePipelineViewFamilySetting.generated.h"

class FSceneViewFamily;

UCLASS(MinimalAPI, Blueprintable, Abstract)
class UMoviePipelineViewFamilySetting : public UMoviePipelineSetting
{
	GENERATED_BODY()
public:
	virtual bool IsValidOnShots() const override { return true; }
	virtual bool IsValidOnPrimary() const override { return true; }

	/** Allows all Output settings to affect the ViewFamily's Render settings before Rendering starts. */
	virtual void SetupViewFamily(FSceneViewFamily& ViewFamily) PURE_VIRTUAL(UMoviePipelineViewFamilySetting::SetupViewFamily, );
};
