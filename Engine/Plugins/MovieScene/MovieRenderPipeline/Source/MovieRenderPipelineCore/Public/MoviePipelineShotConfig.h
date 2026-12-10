// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "MoviePipelineConfigBase.h"

#include "MoviePipelineShotConfig.generated.h"


// Forward Declares
class UMoviePipelineRenderPass;

UCLASS(MinimalAPI, Blueprintable)
class UMoviePipelineShotConfig : public UMoviePipelineConfigBase
{
	GENERATED_BODY()
	
public:
	UMoviePipelineShotConfig()
	{
	}
	

protected:
	virtual bool CanSettingBeAdded(const UMoviePipelineSetting* InSetting) const override
	{
		check(InSetting);
		return InSetting->IsValidOnShots();
	}

};
