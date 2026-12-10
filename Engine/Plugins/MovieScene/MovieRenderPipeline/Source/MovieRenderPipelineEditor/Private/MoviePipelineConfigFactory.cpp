// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoviePipelineConfigFactory.h"
#include "MoviePipelinePrimaryConfig.h"
#include "MoviePipelineShotConfig.h"
#include "AssetTypeCategories.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoviePipelineConfigFactory)

UMoviePipelinePrimaryConfigFactory::UMoviePipelinePrimaryConfigFactory()
{
	bCreateNew = true;
	bEditAfterNew = false;
	SupportedClass = UMoviePipelinePrimaryConfig::StaticClass();
}

UObject* UMoviePipelinePrimaryConfigFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UMoviePipelinePrimaryConfig>(InParent, Class, Name, Flags);
}

uint32 UMoviePipelinePrimaryConfigFactory::GetMenuCategories() const
{
	return EAssetTypeCategories::Type::None; 
}

UMoviePipelineShotConfigFactory::UMoviePipelineShotConfigFactory()
{
	bCreateNew = true;
	bEditAfterNew = false;
	SupportedClass = UMoviePipelineShotConfig::StaticClass();
}

UObject* UMoviePipelineShotConfigFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UMoviePipelineShotConfig>(InParent, Class, Name, Flags);
}

uint32 UMoviePipelineShotConfigFactory::GetMenuCategories() const
{
	return EAssetTypeCategories::Type::None; 
}
