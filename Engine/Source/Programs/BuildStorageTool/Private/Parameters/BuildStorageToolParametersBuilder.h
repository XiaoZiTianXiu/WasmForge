// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#include "Misc/ConfigCacheIni.h"
#include "BuildStorageToolParameters.h"

class FBuildStorageToolParametersBuilder
{
public:
	FBuildStorageToolParametersBuilder();
	FBuildStorageToolParameters Build();

private:
	FConfigFile* BuildStorageToolConfig;
private:
	FGeneralParameters BuildGeneralParameters();
	
	FString SectionToText(const FConfigSection& InSection) const;
};
